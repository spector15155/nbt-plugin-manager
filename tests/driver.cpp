// Host-only fault injection entry point. Never included in target builds.
#include "../src/engine.hpp"
#include "../hmi/start_guard.hpp"
int main(int argc, char** argv) {
    try {
        npm::need(argc >= 3, "PM003", "driver ROOT COMMAND ...");
        npm::Layout l(argv[1]); std::string command(argv[2]);
        if (command == "guard") {
            npm::need(argc == 5, "PM003", "guard reviewed now");
            printf("%s\n", npmguard::acquire(l, std::string(argv[3]) == "reviewed", atol(argv[4])) ? "allowed" : "denied"); return 0;
        }
        if (command == "approved") { printf("%s\n", npmApprovedHmiProfile(npm::deviceFingerprint(l)) ? "yes" : "no"); return 0; }
        if (command == "recover") { npm::restore(l, npm::reference(l.state + "/pending"), argc > 3 ? atoi(argv[3]) : -1); return 0; }
        npm::need(argc >= 5, "PM003", "driver ROOT plan|apply ACTION ARG [TOKEN] [FAULT]");
        if (command == "plan") { printf("%s\n", npm::plan(l, argv[3], argv[4]).token.c_str()); return 0; }
        npm::need(argc >= 6, "PM003", "Missing token");
        npm::apply(l, argv[3], argv[4], argv[5], argc > 6 ? atoi(argv[6]) : -1); return 0;
    } catch (const std::exception& e) { fprintf(stderr, "%s\n", e.what()); return 1; }
}
