#include "bench_window.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace {
constexpr std::size_t maxUdpPayload = 65507;
constexpr std::string_view digits = "0123456789ABCDEF";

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

    gateway_.set_text("127.0.0.1");
    for (auto *port : {&remotePort_, &localPort_}) {
        port->set_range(1, 65535);
        port->set_increments(1, 100);
        port->set_numeric(true);
    }
    remotePort_.set_value(20000);
    localPort_.set_value(20001);
    mode_.append("J1939 ASCII frame");
    mode_.append("Raw UDP bytes");
    mode_.set_active(0);
    identifier_.set_placeholder_text("18FEF100");
    payload_.set_placeholder_text("00 11 22 33");
    payload_.set_max_length(3 * maxUdpPayload);

    addRow("_Gateway IPv4 address", gateway_, 0);
    addRow("Gateway UDP _port", remotePort_, 1);
    addRow("_Local UDP port", localPort_, 2);
    form_.attach(listen_, 1, 3);
    addRow("_Encoding", mode_, 4);
    addRow("29-bit CAN _ID (hex)", identifier_, 5);
    addRow("_Payload (hex)", payload_, 6);
    form_.attach(send_, 1, 7);

    status_.set_xalign(0);
    status_.set_line_wrap(true);
    layout_.pack_start(status_, Gtk::PACK_SHRINK);
    log_.set_editable(false);
    log_.set_monospace(true);
    scroll_.add(log_);
    layout_.pack_start(scroll_);

    listen_.signal_clicked().connect([this] { toggleListening(); });
    send_.signal_clicked().connect([this] { sendPacket(); });
    mode_.signal_changed().connect([this] {
        identifier_.set_sensitive(mode_.get_active_row_number() == 0);
    });
    show_all_children();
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
    if (socket_ >= 0) {
        ::close(socket_);
        socket_ = -1;
    }
    listen_.set_label("Start listening");
    localPort_.set_sensitive(true);
}

void BenchWindow::toggleListening()
{
    if (socket_ >= 0) {
        closeSocket();
        status_.set_text("Socket closed");
        return;
    }
    socket_ = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(localPort_.get_value_as_int());
    if (socket_ < 0 || bind(socket_, reinterpret_cast<sockaddr *>(&local), sizeof(local)) < 0) {
        const auto error = std::string(std::strerror(errno));
        closeSocket();
        status_.set_text(error);
        return;
    }
    watch_ = Glib::signal_io().connect(
        sigc::mem_fun(*this, &BenchWindow::receivePackets), socket_,
        Glib::IO_IN | Glib::IO_ERR | Glib::IO_HUP | Glib::IO_NVAL);
    localPort_.set_sensitive(false);
    listen_.set_label("Stop listening");
    status_.set_text("Listening on UDP port " + std::to_string(localPort_.get_value_as_int()));
}

bool BenchWindow::receivePackets(Glib::IOCondition condition)
{
    std::array<char, maxUdpPayload> data;
    for (int i = 0; i < 32 && (condition & Glib::IO_IN); ++i) {
        sockaddr_in sender{};
        socklen_t senderSize = sizeof(sender);
        const auto count = recvfrom(socket_, data.data(), data.size(), 0,
                                    reinterpret_cast<sockaddr *>(&sender), &senderSize);
        if (count >= 0) {
            append("RX", sender, std::string_view(data.data(), count));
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
    if (socket_ < 0) {
        status_.set_text("Start listening before sending.");
        return;
    }
    sockaddr_in gateway{};
    gateway.sin_family = AF_INET;
    gateway.sin_port = htons(remotePort_.get_value_as_int());
    if (inet_pton(AF_INET, gateway_.get_text().c_str(), &gateway.sin_addr) != 1) {
        status_.set_text("Enter a valid gateway IPv4 address.");
        return;
    }

    std::string hex;
    const auto payloadText = payload_.get_text();
    for (unsigned char ch : payloadText.raw()) {
        if (g_ascii_isspace(ch))
            continue;
        const auto nibble = g_ascii_xdigit_value(ch);
        if (nibble < 0) {
            status_.set_text("Enter hexadecimal payload bytes.");
            return;
        }
        hex += digits[nibble];
    }
    if (hex.size() % 2 != 0 || hex.size() > 2 * maxUdpPayload) {
        status_.set_text("Enter complete hexadecimal bytes within the UDP size limit.");
        return;
    }

    std::string packet;
    if (mode_.get_active_row_number() == 0) {
        const auto id = identifier_.get_text().uppercase().raw();
        if (id.size() != 8 || id[0] > '1' ||
            id.find_first_not_of(digits) != std::string::npos || hex.size() > 16) {
            status_.set_text("Enter an eight-digit 29-bit CAN ID and up to eight data bytes.");
            return;
        }
        packet = id + '#' + hex;
    } else {
        for (std::size_t i = 0; i < hex.size(); i += 2)
            packet += static_cast<char>((g_ascii_xdigit_value(hex[i]) << 4) |
                                         g_ascii_xdigit_value(hex[i + 1]));
    }
    const auto count = sendto(socket_, packet.data(), packet.size(), 0,
                              reinterpret_cast<sockaddr *>(&gateway), sizeof(gateway));
    if (count < 0) {
        status_.set_text(std::strerror(errno));
        return;
    }
    append("TX", gateway, packet);
    status_.set_text("Sent " + std::to_string(count) + " bytes from UDP port " +
                     std::to_string(localPort_.get_value_as_int()));
}

void BenchWindow::append(const char *direction, const sockaddr_in &peer, std::string_view packet)
{
    char address[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &peer.sin_addr, address, sizeof(address));
    const auto buffer = log_.get_buffer();
    if (buffer->get_line_count() > 2000)
        buffer->erase(buffer->begin(), buffer->get_iter_at_line(1));
    const auto time = Glib::DateTime::create_now_local().format("%H:%M:%S.%f").raw();
    buffer->insert(buffer->end(), time +
        "  " + direction + "  " + address + ":" + std::to_string(ntohs(peer.sin_port)) +
        "  " + describe(packet) + "\n");
    auto end = buffer->end();
    log_.scroll_to(end);
}
