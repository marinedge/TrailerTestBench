#pragma once

#include "udp_service.h"
#include "mcu_status_generator.h"

#include <gtkmm.h>
#include <gtkmm/window.h>

#include <string_view>


class BenchWindow : public Gtk::Window {
public:
    BenchWindow();

    ~BenchWindow() override;

private:

    void closeSocket();

    void toggleListening();

    bool receivePackets(Glib::IOCondition condition);

    void sendPacket();
    void toggleGeneration();
    void stopGeneration();
    Gtk::Button generate_{"Start MCU messages"};
    std::array<sigc::connection, 4> timers_;
    McuStatusGenerator generator_;

    void append(const char *direction, const sockaddr_in &peer, std::string_view packet,
                std::string_view details = {});

    Gtk::Box layout_{Gtk::ORIENTATION_VERTICAL, 8};
    Gtk::Grid vcu_;
    Gtk::ComboBoxText enable_, reset_, control_, counter_, shift_;
    Gtk::SpinButton upper_, lower_, torque_, speed_;
    Gtk::Label limitUnits_;
    void setupVcu();
    std::string vcuPacket();
    Gtk::Button listen_{"Start listening"}, send_{"Send VCU command"};
    Gtk::Label status_{"Socket closed"};
    Gtk::ScrolledWindow scroll_;
    Gtk::TextView log_;
    UdpService udp_;
    sigc::connection watch_;
};
