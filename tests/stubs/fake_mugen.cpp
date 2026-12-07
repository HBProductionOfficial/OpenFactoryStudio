// Fake mugen.exe for the Run in engine tests. It logs what it was given.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>

namespace {

// Does what OFS's Lua mod does in Ikemen GO: reports P1 (56) and P2 (57) each frame and reads the commands.
// On frame 10 P1 comes into the first watched state and the game stops there.
void fakeIkemenDebugger(const std::string& folder, int waitMs)
{
    int time = 0;
    int state = 0;
    int seq = -1;
    int steps = 0;
    int stepsDone = 0;
    int hits = 0;
    int reports = 0;
    int watched = -1;
    bool paused = false;
    bool entered = false;
    auto readCommands = [&] {
        std::ifstream in(folder + "/commands.txt");
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (text.find("\nend ") == std::string::npos)
            return;
        std::istringstream lines(text);
        std::string key;
        int newSeq = seq;
        int pause = 0;
        int seen = 0;
        while (lines >> key) {
            if (key == "seq")
                lines >> newSeq;
            else if (key == "pause")
                lines >> pause;
            else if (key == "steps")
                lines >> steps;
            else if (key == "hits")
                lines >> seen;
            else if (key == "watch" && lines.peek() == ' ')
                lines >> watched;
        }
        // Going on waits until OFS has seen the last stop.
        if (newSeq != seq && (pause != 0 || hits <= seen)) {
            seq = newSeq;
            paused = pause != 0;
        }
    };
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    while (std::chrono::steady_clock::now() < end) {
        readCommands();
        if (!paused) {
            ++time;
            if (time >= 10 && watched >= 0 && !entered) {
                entered = true;
                state = watched;
                paused = true;
                ++hits;
            }
        } else if (stepsDone < steps) {
            ++stepsDone;
            ++time;
        }
        std::ofstream out(folder + "/state.txt", std::ios::trunc);
        ++reports;
        out << "report " << reports << "\nack " << seq << "\ntime " << time << "\nround 2 1\nhit " << hits
            << " 56:" << state << "\npaused " << (paused ? 1 : 0) << "\nplayer 1 0 56 - Debugged\nstateno " << state
            << "\ntime " << time << "\nlife 1000\nplayer 2 0 57 - Kung Fu Man\nstateno 0\nlife 1000\nend " << reports
            << "\n";
        out.close();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

} // namespace

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    const bool ikemen = argc > 0 && fs::path(argv[0]).filename().string().rfind("Ikemen_GO", 0) == 0;
    std::ofstream file;
    if (!ikemen)
        file.open("mugen.log");
    std::ostream& log = ikemen ? std::cout : static_cast<std::ostream&>(file);
    log << "Fake engine status log\n";
    log << "Arguments:";
    for (int i = 1; i < argc; ++i)
        log << ' ' << argv[i];
    log << '\n';
    log << "Working folder: " << fs::current_path().generic_string() << '\n';
    if (argc > 1) {
        const fs::path def = fs::path("chars") / argv[1] / (std::string(argv[1]) + ".def");
        log << "Character definition: " << (fs::exists(def) ? "found" : "missing") << '\n';
    }
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "-r") {
            const fs::path system = fs::path("data") / argv[i + 1] / "system.def";
            log << "Motif definition: " << (fs::exists(system) ? "found" : "missing") << '\n';
        }
    }
    // Flush now so an engine stopped while it waits (Debug > Stop) has still written this much.
    log.flush();
    int waitMs = 0;
#if defined(_MSC_VER)
    char* wait = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&wait, &length, "OFS_FAKE_ENGINE_WAIT_MS") == 0 && wait) {
        waitMs = std::atoi(wait);
        std::free(wait);
    }
#else
    if (const char* wait = std::getenv("OFS_FAKE_ENGINE_WAIT_MS"))
        waitMs = std::atoi(wait);
#endif
    std::string debugFolder;
    for (int i = 1; ikemen && i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "-ofsdebug")
            debugFolder = argv[i + 1];
    }
    if (!debugFolder.empty())
        fakeIkemenDebugger(debugFolder, waitMs);
    else if (waitMs > 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(waitMs));
        // With OFS_FAKE_ENGINE_FAIL set it stops the way M.U.G.E.N does after an error box.
#if defined(_MSC_VER)
    char* fail = nullptr;
    std::size_t failLength = 0;
    const bool failing = _dupenv_s(&fail, &failLength, "OFS_FAKE_ENGINE_FAIL") == 0 && fail;
    std::free(fail);
#else
    const bool failing = std::getenv("OFS_FAKE_ENGINE_FAIL") != nullptr;
#endif
    if (failing) {
        log << "Exit with an error.\n";
        return 1;
    }
    log << "Log file successfully closed.\n";
    return 0;
}
