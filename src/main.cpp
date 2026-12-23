#include "platform/platform.hpp"
#include "ui/app.hpp"

int main(int, char**) {
    std::unique_ptr<pm::Platform> platform = pm::create_platform();
    pm::App app(*platform);
    return app.run();
}
