#include "bench_window.h"
#include "mcu_j1939.h"
#include "peak_message.h"

#include <arpa/inet.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <exception>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace {
constexpr std::string_view digits = "0123456789ABCDEF";

std::string describeDecoded(const UdpService::DecodedMessage &decoded)
{
    std::ostringstream text;
    if (const auto *process = std::get_if<imu::ProcessData>(&decoded)) {
        text << "  IMU PDO " << process->pdo;
        for (const auto &value : process->measurements) {
            text << "  " << value.name << '=' << value.physical << ' ' << value.unit;
            if (!value.reliable)
                text << " (unreliable)";
        }
    } else if (const auto *claim = std::get_if<imu::AddressClaim>(&decoded)) {
        text << "  IMU address claim, NAME 0x" << std::hex << claim->name;
    } else if (const auto *answer = std::get_if<imu::ParameterAnswer>(&decoded)) {
        text << "  IMU parameter reply, code 0x" << std::hex << static_cast<unsigned>(answer->code);
        if (answer->index)
            text << ", index 0x" << static_cast<unsigned>(*answer->index);
    } else if (const auto *message = std::get_if<mcu::DecodedMessage>(&decoded)) {
        text << "  MCU";
        for (const auto &signal : message->signals)
            text << "  " << signal.name << '=' << signal.physical << ' ' << signal.unit;
        for (const auto &fault : message->activeFaults)
            text << "  " << fault.name << " (level " << fault.level << ')';
    }
    return text.str();
}

std::string describe(std::string_view packet)
{
    constexpr auto hex = "0123456789abcdefABCDEF";
    if (packet.size() >= 9 && packet.size() <= 25 && packet.size() % 2 == 1 &&
        packet[0] >= '0' && packet[0] <= '1' && packet[8] == '#' &&
        packet.substr(0, 8).find_first_not_of(hex) == std::string_view::npos &&
        packet.substr(9).find_first_not_of(hex) == std::string_view::npos) {
        const auto id = std::stoul(std::string(packet.substr(0, 8)), nullptr, 16);
        const auto format = (id >> 16) & 0xff;
        const auto pgn = (id >> 8) & (format < 240 ? 0x3ff00 : 0x3ffff);
        std::ostringstream line;
        line << packet << "  PGN 0x" << std::hex << std::setw(5) << std::setfill('0')
             << pgn << "  priority " << std::dec << (id >> 26) << "  source 0x"
             << std::hex << std::setw(2) << (id & 0xff);
        if (format < 240)
            line << "  destination 0x" << std::setw(2) << ((id >> 8) & 0xff);
        return line.str();
    }
    auto line = "Raw UDP (" + std::to_string(packet.size()) + " bytes)";
    for (unsigned char byte : packet) {
        line += ' ';
        line += digits[byte >> 4];
        line += digits[byte & 0xf];
    }
    return line;
}
}

BenchWindow::BenchWindow()
{
    set_title("Trailer Test Bench — J1939 over UDP");
    set_default_size(840, 560);
    set_border_width(12);
    add(layout_);
    layout_.pack_start(form_, Gtk::PACK_SHRINK);
    form_.set_column_spacing(10);
    form_.set_row_spacing(6);

    localPort_.set_range(1, 65535);
    localPort_.set_increments(1, 100);
    localPort_.set_numeric(true);
    localPort_.set_value(20001);

    addRow("_Local UDP port", localPort_, 0);
    form_.attach(listen_, 1, 1);
    setupVcu();
    form_.attach(vcu_, 0, 2, 2, 1);
    form_.attach(send_, 1, 3);

    status_.set_xalign(0);
    status_.set_line_wrap(true);
    layout_.pack_start(status_, Gtk::PACK_SHRINK);
    log_.set_editable(false);
    log_.set_monospace(true);
    scroll_.add(log_);
    layout_.pack_start(scroll_);

    listen_.signal_clicked().connect([this] { toggleListening(); });
    send_.signal_clicked().connect([this] { sendPacket(); });
    show_all_children();
}

void BenchWindow::setupVcu()
{
    vcu_.set_column_spacing(10);
    vcu_.set_row_spacing(6);
    auto field = [this](int col, int row, const char *name, Gtk::Widget &widget) {
        auto label = Gtk::manage(new Gtk::Label(name));
        label->set_xalign(0);
        vcu_.attach(*label, col, row);
        widget.set_hexpand(true);
        vcu_.attach(widget, col + 1, row);
    };
    field(0, 0, "MCU enable", enable_);
    field(0, 1, "Fault reset", reset_);
    field(0, 2, "Control mode", control_);
    field(0, 3, "Live counter", counter_);
    field(0, 4, "Shift flag", shift_);
    field(2, 0, "Demand torque (Nm)", torque_);
    field(2, 1, "Demand speed (rpm)", speed_);
    vcu_.attach(limitUnits_, 2, 2, 2, 1);
    field(2, 3, "Upper (+)", upper_);
    field(2, 4, "Lower (− magnitude)", lower_);
    for (auto box : {&enable_, &reset_}) {
        box->append("0 — Disable");
        box->append("1 — Enable");
        box->set_active(0);
    }
    reset_.set_tooltip_text("Reset only when stationary and safe, with MCU disabled.");
    control_.append("1 — Speed control");
    control_.append("2 — Torque control");
    control_.append("3 — Active discharge");
    control_.set_tooltip_text("Active discharge requires the main contactor open and MCU enabled.");
    for (int i = 0; i < 8; ++i)
        counter_.append(std::to_string(i));
    counter_.set_active(0);
    shift_.append("0 — No shift");
    shift_.append("1 — Shift");
    shift_.set_active(0);
    for (auto spin : {&upper_, &lower_, &torque_, &speed_}) {
        spin->set_numeric(true);
        spin->set_increments(1, 100);
    }
    torque_.set_range(-5000, 5000);
    speed_.set_range(-15000, 15000);
    control_.signal_changed().connect([this] {
        const int mode = control_.get_active_row_number();
        const int step = mode == 1 ? 4 : 1;
        limitUnits_.set_text(mode == 0 ? "Torque limits (Nm)" :
                             mode == 1 ? "Speed limits (rpm, multiples of 4)" : "Limits inactive");
        for (auto limit : {&upper_, &lower_}) {
            limit->set_value(0);
            limit->set_range(0, 4095 * step);
            limit->set_increments(step, 100 * step);
            limit->set_sensitive(mode != 2);
        }
    });
    control_.set_active(0);
}

std::string BenchWindow::vcuPacket()
{
    const auto frame = mcu::encode({
        enable_.get_active_row_number() == 1, reset_.get_active_row_number() == 1,
        static_cast<mcu::ControlMode>(control_.get_active_row_number() + 1),
        counter_.get_active_row_number(), shift_.get_active_row_number() == 1,
        upper_.get_value_as_int(), lower_.get_value_as_int(),
        torque_.get_value_as_int(), speed_.get_value_as_int()
    });
    if (!frame) {
        status_.set_text("Fault reset requires MCU disabled. Speed limits must be multiples of 4 rpm.");
        return {};
    }
    const auto id = udp_.vcuCanId();
    const PeakMessage message(PeakMessage::J1939Identifier{
        static_cast<std::uint8_t>(id >> 26), bool(id & (1u << 25)), bool(id & (1u << 24)),
        static_cast<std::uint8_t>(id >> 16), static_cast<std::uint8_t>(id >> 8),
        static_cast<std::uint8_t>(id)
    }, frame->data);
    const auto &bytes = message.bytes();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

BenchWindow::~BenchWindow() { closeSocket(); }

void BenchWindow::addRow(const char *title, Gtk::Widget &field, int row)
{
    auto *label = Gtk::manage(new Gtk::Label(title, true));
    label->set_xalign(0);
    label->set_mnemonic_widget(field);
    field.set_hexpand(true);
    form_.attach(*label, 0, row);
    form_.attach(field, 1, row);
}

void BenchWindow::closeSocket()
{
    watch_.disconnect();
    udp_.close();
    listen_.set_label("Start listening");
    localPort_.set_sensitive(true);
}

void BenchWindow::toggleListening()
{
    if (udp_.descriptor() >= 0) {
        closeSocket();
        status_.set_text("Socket closed");
        return;
    }
    try {
        udp_.open(localPort_.get_value_as_int());
    } catch (const std::exception &error) {
        status_.set_text(error.what());
        return;
    }
    watch_ = Glib::signal_io().connect(
        sigc::mem_fun(*this, &BenchWindow::receivePackets), udp_.descriptor(),
        Glib::IO_IN | Glib::IO_ERR | Glib::IO_HUP | Glib::IO_NVAL);
    localPort_.set_sensitive(false);
    listen_.set_label("Stop listening");
    status_.set_text("Listening on UDP port " + std::to_string(localPort_.get_value_as_int()));
}

bool BenchWindow::receivePackets(Glib::IOCondition condition)
{
    std::array<char, UdpService::maxPayload> data;
    for (int i = 0; i < 32 && (condition & Glib::IO_IN); ++i) {
        sockaddr_in sender{};
        UdpService::DecodedMessage decoded;
        const auto count = udp_.receive(data.data(), data.size(), sender, decoded);
        if (count == UdpService::filtered)
            continue;
        if (count >= 0) {
            append("RX", sender, std::string_view(data.data(), count), describeDecoded(decoded));
            continue;
        }
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            status_.set_text(std::strerror(errno));
        break;
    }
    if (condition & (Glib::IO_ERR | Glib::IO_HUP | Glib::IO_NVAL)) {
        closeSocket();
        status_.set_text("UDP socket error. Start listening to reopen the socket.");
        return false;
    }
    return true;
}

void BenchWindow::sendPacket()
{
    if (udp_.descriptor() < 0) {
        status_.set_text("Start listening before sending.");
        return;
    }
    const auto packet = vcuPacket();
    if (packet.empty())
        return;
    try {
        const auto count = udp_.send(packet);
        counter_.set_active((counter_.get_active_row_number() + 1) % 8);
        append("TX", udp_.gateway(), packet);
        status_.set_text("Sent " + std::to_string(count) + " bytes from UDP port " +
                         std::to_string(localPort_.get_value_as_int()));
    } catch (const std::exception &error) {
        status_.set_text(error.what());
    }
}

void BenchWindow::append(const char *direction, const sockaddr_in &peer, std::string_view packet,
                         std::string_view details)
{
    char address[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &peer.sin_addr, address, sizeof(address));
    const auto buffer = log_.get_buffer();
    if (buffer->get_line_count() > 2000)
        buffer->erase(buffer->begin(), buffer->get_iter_at_line(1));
    const auto time = Glib::DateTime::create_now_local().format("%H:%M:%S.%f").raw();
    buffer->insert(buffer->end(), time +
        "  " + direction + "  " + address + ":" + std::to_string(ntohs(peer.sin_port)) +
        "  " + describe(packet) + std::string(details) + "\n");
    auto end = buffer->end();
    log_.scroll_to(end);
}
