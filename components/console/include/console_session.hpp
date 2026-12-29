/*
 * One text interface's conversation: collects bytes into lines, runs them in
 * command or CLI mode, and writes the replies. Plain C++, used by UART and
 * Telnet alike. One task per session.
 */
#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "nexus.hpp"

namespace console {

/* An export lists each user's commands on one line, so lines can be long. */
inline constexpr size_t kMaxLine = 12288;
inline constexpr size_t kMaxJson = 24576;

/* CLI mode's commands. Both run with the execution lock held, so they return
 * their output instead of writing it. */
class CliBackend {
public:
    virtual ~CliBackend() = default;
    virtual std::string run(std::string_view line) = 0;
    virtual std::string import_json(const std::string &json) = 0;
};

/* Gets text with "\n" line endings. */
using Writer = std::function<void(std::string_view)>;

class Session {
public:
    /* cli is this interface's mode flag, also set by the command that enters
     * CLI mode. echo repeats what is typed, for terminals that do not. */
    Session(nexus::Nexus &nexus, bool &cli, CliBackend &backend, Writer write, bool echo);

    void feed(std::string_view bytes);

private:
    void line_done();
    void import_line();
    void run_cli(const std::function<std::string()> &work);
    void print(std::string_view text) { write_(text); }

    nexus::Nexus &nexus_;
    bool &cli_;
    CliBackend &backend_;
    Writer write_;
    const bool echo_;

    std::string line_;
    std::string json_;
    bool line_fits_ = true;
    bool json_fits_ = true;
    bool importing_ = false;
    char previous_ = 0;
};

/* Removes Telnet's in-band negotiation, refusing every option. */
class TelnetFilter {
public:
    /* The typed bytes in input. Anything to send back is added to reply. */
    std::string filter(std::string_view input, std::string &reply);

private:
    enum class State { Data, Command, Option, Sub, SubCommand };
    State state_ = State::Data;
    unsigned char verb_ = 0;
};

}  // namespace console
