#include "bench_window.h"

#include <gtkmm/application.h>

int main(int argc, char **argv)
{
    const auto app = Gtk::Application::create(argc, argv, "org.trailertestbench.App");
    BenchWindow window;
    return app->run(window);
}
