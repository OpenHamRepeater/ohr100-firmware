#include "console_session.hpp"

namespace console {

Session::Session(nexus::Nexus &nexus, bool &cli, ImportBackend &backend, Writer write, bool echo)
    : nexus_(nexus), cli_(cli), backend_(backend), write_(std::move(write)), echo_(echo)
{
}

void Session::feed(std::string_view bytes)
{
    for (const char c : bytes) {
        const bool second_of_crlf = (c == '\n' && previous_ == '\r');
        previous_ = c;
        /* NUL follows a bare CR on Telnet. */
        if (second_of_crlf || c == '\0' || in_escape(c)) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (echo_) {
                print("\n");
            }
            /* In CLI mode most of what is typed (help, exit, mistakes,
             * pasted JSON) needs no permission, but the user is not idle. */
            if (cli_) {
                nexus_.keep_alive();
            }
            /* Say why before the command is refused. */
            if (nexus_.take_timeout()) {
                print_timeout();
            }
            if (importing_) {
                import_line();
            } else {
                line_done();
            }
            line_.clear();
            line_fits_ = true;
            if (!importing_) {
                prompt();
            }
        } else if (c == '\b' || c == 0x7f) {
            if (!line_.empty()) {
                line_.pop_back();
                if (echo_) {
                    print("\b \b");
                }
            }
        } else if (line_.size() < kMaxLine) {
            line_ += c;
            if (echo_) {
                print(std::string_view(&c, 1));
            }
        } else {
            line_fits_ = false;
        }
    }
}

void Session::print_timeout()
{
    print(cli_ ? "Logged out: idle timeout. Type exit, then log in again\n"
               : "Logged out: idle timeout\n");
}

void Session::poll()
{
    if (!nexus_.take_timeout()) {
        return;
    }
    print("\n");                /* leave the prompt's line */
    print_timeout();
    if (!importing_) {
        prompt();
        if (echo_) {
            print(line_);       /* what was half typed */
        }
    }
}

/*
 * There is no cursor movement, so arrow and other special keys are ignored.
 * Terminals send them as ESC [ parameters final (arrows, Delete, F5 and up) or
 * ESC O final (arrows in application mode, F1 to F4). State is kept between
 * calls, as a sequence may arrive in pieces. Anything that does not fit, such
 * as Enter, ends the sequence and is treated as typed.
 */
bool Session::in_escape(char c)
{
    if (c == 0x1b) {
        escape_ = Escape::Started;
        return true;
    }
    switch (escape_) {
        case Escape::None:
            return false;
        case Escape::Started:
            if (c == '[') {
                escape_ = Escape::Csi;
                return true;
            }
            if (c == 'O') {
                escape_ = Escape::Ss3;
                return true;
            }
            break;          /* only the Escape key */
        case Escape::Csi:
            if (c >= 0x20 && c <= 0x3f) {
                return true;
            }
            [[fallthrough]];
        case Escape::Ss3:
            if (c >= 0x40 && c <= 0x7e) {
                escape_ = Escape::None;
                return true;
            }
            break;
    }
    escape_ = Escape::None;
    return false;
}

/* The line without its comment: ';' and everything after it, also trims trailing whitespace */
static std::string_view without_comment(std::string_view line)
{
    const size_t comment = line.find(';');
    if (comment == std::string_view::npos) {
        return line;
    }
    // remove trailing whitespace after removing comment
    line = line.substr(0, comment);
    const size_t last = line.find_last_not_of(" \t");
    return line.substr(0, last == std::string_view::npos ? 0 : last + 1);
}

void Session::line_done()
{
    if (line_fits_) {
        line_.resize(without_comment(line_).size());
    }
    if (!line_fits_) {
        print("ERR line too long\n");
    } else if (!cli_) {
        if (line_.empty()) {
            return;
        }
        const nexus::CommandResult result = nexus_.submit(line_);
        std::string reply =
            result.ok() ? "OK" : "ERR " + std::to_string(result.errorCode);
        if (!result.message.empty()) {
            reply += " " + result.message;
        }
        print(reply + "\n");
    } else if (line_ == "exit") {
        cli_ = false;
        print("OK command mode\n");
    } else if (line_ == "config import") {
        /* Refuse before the paste, and check again when it ends. */
        const nexus::CommandResult allowed = nexus_.run_permitted(
            nexus::permission::kCliWrite, [] { return nexus::CommandResult::success(); });
        if (!allowed.ok()) {
            print("ERR " + std::to_string(allowed.errorCode) + " " + allowed.message + "\n");
            return;
        }
        importing_ = true;
        json_.clear();
        json_fits_ = true;
        print("Paste JSON, then END (or CANCEL)\n");
    } else if (!line_.empty()) {
        const nexus::CommandResult result = nexus_.submit_cli(line_);
        if (result.ok()) {
            print(result.message);
        } else {
            print("ERR " + std::to_string(result.errorCode) + " " + result.message + "\n");
        }
    }
}

/* Collect JSON lines up to a line saying END (or CANCEL), then import. Other
 * interfaces carry on meanwhile: nothing is locked until END. */
void Session::import_line()
{
    /* JSON is kept whole, as its strings may hold ';'. Only the line that ends
     * it may carry a comment. */
    const std::string_view word = without_comment(line_);
    if (word != "END" && word != "CANCEL") {
        if (!line_fits_ || json_.size() + line_.size() + 2 > kMaxJson) {
            json_fits_ = false;     /* keep reading so the rest is not run */
        } else {
            json_ += line_;
            json_ += '\n';
        }
        return;
    }
    importing_ = false;
    if (word == "CANCEL") {
        print("Cancelled\n");
    } else if (!json_fits_) {
        print("ERR input too long\n");
    } else {
        const nexus::CommandResult result = nexus_.run_permitted(
            nexus::permission::kCliWrite,
            [this] { return nexus::CommandResult::success(backend_.import_json(json_)); });
        print(result.ok() ? result.message
                          : "ERR " + std::to_string(result.errorCode) + " " + result.message + "\n");
    }
    std::string().swap(json_);
}

std::string TelnetFilter::filter(std::string_view input, std::string &reply)
{
    constexpr unsigned char kIac = 255, kSe = 240, kSb = 250, kWill = 251, kWont = 252,
                            kDo = 253, kDont = 254;
    std::string data;
    for (const char raw : input) {
        const auto c = static_cast<unsigned char>(raw);
        switch (state_) {
        case State::Data:
            if (c == kIac) {
                state_ = State::Command;
            } else {
                data += raw;
            }
            break;
        case State::Command:
            state_ = State::Data;
            if (c == kIac) {
                data += raw;
            } else if (c >= kWill && c <= kDont) {
                verb_ = c;
                state_ = State::Option;
            } else if (c == kSb) {
                state_ = State::Sub;
            }
            break;
        case State::Option:
            if (verb_ == kDo || verb_ == kWill) {
                reply += static_cast<char>(kIac);
                reply += static_cast<char>(verb_ == kDo ? kWont : kDont);
                reply += raw;
            }
            state_ = State::Data;
            break;
        case State::Sub:
            if (c == kIac) {
                state_ = State::SubCommand;
            }
            break;
        case State::SubCommand:
            state_ = c == kSe ? State::Data : State::Sub;
            break;
        }
    }
    return data;
}

}  // namespace console
