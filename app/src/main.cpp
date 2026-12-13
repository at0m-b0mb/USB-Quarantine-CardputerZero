#include "app.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--version") {
            std::printf("usb-quarantine %s\n", USB_QUARANTINE_VERSION);
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::printf(
                "usb-quarantine -- see what a USB device says it is\n\n"
                "  (no arguments)   run the app\n"
                "  --version        print the version\n\n"
                "It reads the description a device gives of itself. A device can lie\n"
                "in it, so a good grade means nothing odd was said, not that it is\n"
                "harmless.\n");
            return 0;
        }
        std::fprintf(stderr, "unknown option: %s (try --help)\n", argv[i]);
        return 2;
    }
    app::Application application;
    return application.run();
}
