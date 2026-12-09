#pragma once

#include <gtkmm.h>
#include <gtkmm/window.h>

#include <string_view>

struct sockaddr_in;

class BenchWindow : public Gtk::Window {
public:
    BenchWindow();

    ~BenchWindow() override;

private:
    void addRow(const char *title, Gtk::Widget &field, int row);

    void closeSocket();

    void toggleListening();

    bool receivePackets(Glib::IOCondition condition);

    void sendPacket();

    void append(const char *direction, const sockaddr_in &peer, std::string_view packet);

    Gtk::Box layout_{Gtk::ORIENTATION_VERTICAL, 8};
    Gtk::Grid form_;
    Gtk::Entry gateway_, identifier_, payload_;
    Gtk::SpinButton remotePort_, localPort_;
    Gtk::ComboBoxText mode_;
    Gtk::Button listen_{"Start listening"}, send_{"Send datagram"};
    Gtk::Label status_{"Socket closed"};
    Gtk::ScrolledWindow scroll_;
    Gtk::TextView log_;
    int socket_ = -1;
    sigc::connection watch_;
};
