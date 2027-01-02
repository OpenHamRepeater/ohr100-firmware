/* Runs on a PC. See tests/unit/test_console_host.py. */
#include <cstdio>
#include <utility>

#include "console_session.hpp"

using namespace console;
using namespace nexus;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

struct TestLock final : ExecutionLock {
    bool held = false;
    bool busy = false;
    bool try_lock_for(std::chrono::milliseconds) override
    {
        return !busy && (held = true);
    }
    void unlock() override { held = false; }
};

struct AllowAll final : Authorizer {
    bool may_run(InterfaceId, CommandId) override { return true; }
};

static TestLock lock;

struct Backend final : ImportBackend {
    std::string last;
    std::string import_json(const std::string &json) override
    {
        CHECK(lock.held);
        last = json;
        return "imported\n";
    }
};

/* One interface and what it has written. */
struct Terminal {
    bool cli = false;
    std::string out;
    Nexus nexus;
    Backend backend;
    Session session;

    Terminal(const CommandRegistry &registry, Authorizer &auth, bool echo = false)
        : nexus(4, registry, lock, auth),
          session(nexus, cli, backend, [this](std::string_view text) {
              CHECK(!lock.held);    /* never write while holding the lock */
              out += text;
          }, echo)
    {
    }
    std::string type(std::string_view text)
    {
        out.clear();
        session.feed(text);
        return without_prompt();
    }
    /* Takes the prompt off the end of the output, into prompt. */
    std::string without_prompt()
    {
        prompt.clear();
        while (out.ends_with("> ") || out.ends_with("# ")) {
            prompt = out.substr(out.size() - 2);
            out.resize(out.size() - 2);     /* blank lines give several */
        }
        return out;
    }
    std::string prompt;
};

static void test_session()
{
    CommandRegistry registry;
    AllowAll auth;
    registry.add({100, "hello", [](InterfaceId, std::string_view) {
                      return CommandResult::success("hi");
                  }});
    CHECK(registry.add_cli("wifi ", [](InterfaceId, std::string_view args) {
        return CommandResult::success("general:" + std::string(args) + "\n");
    }) == CliRegisterError::None);
    CHECK(registry.add_cli("wifi set ", [](InterfaceId, std::string_view args) {
        return CommandResult::success("specific:" + std::string(args) + "\n");
    }) == CliRegisterError::None);
    CHECK(registry.add_cli("wifi fail", [](InterfaceId, std::string_view) {
        return CommandResult::failure(ErrorCode::InvalidArgument, "bad Wi-Fi command");
    }) == CliRegisterError::None);
    CHECK(registry.add_cli("wifi set ", [](InterfaceId, std::string_view) {
        return CommandResult::success("wrong\n");
    }) == CliRegisterError::Duplicate);
    Terminal t(registry, auth);

    CHECK(t.type("100\n") == "OK hi\n");
    CHECK(t.type("100\r") == "OK hi\n");
    CHECK(t.type("100\r\n") == "OK hi\n");             /* one command, not two */
    CHECK(t.type(std::string_view("100\r\0", 5)) == "OK hi\n");
    CHECK(t.type("1") == "" && t.type("00\n") == "OK hi\n");    /* split arrival */
    CHECK(t.type("101\b0\n") == "OK hi\n" && t.type("101\x7f" "0\n") == "OK hi\n");
    CHECK(t.type("\b\n\r\n") == "");
    CHECK(t.type("999\n").starts_with("ERR 2 "));
    CHECK(t.type(std::string(kMaxLine + 1, '1') + "\n") == "ERR line too long\n");
    CHECK(t.type("100\n") == "OK hi\n");

    CHECK(t.type("100 ; say hello\n") == "OK hi\n");
    CHECK(t.type("1;00\n").starts_with("ERR 4 "));      /* the rest is gone */
    CHECK(t.type("; only a comment\n") == "" && t.type("   ; indented\r\n") == "");

    lock.busy = true;
    CHECK(t.type("100\n").starts_with("ERR 1 "));
    lock.busy = false;

    t.cli = true;
    CHECK(t.type("wifi set channel 11\n") == "specific:channel 11\n");
    CHECK(t.type("wifi help\n") == "general:help\n");
    CHECK(t.type("wifi fail\n") == "ERR 4 bad Wi-Fi command\n");
    CHECK(t.type("nope\n") == "ERR 2 Unknown command, type help\n");
    CHECK(t.type("wifi set a\b b\n") == "specific: b\n");
    lock.busy = true;
    CHECK(t.type("wifi set x\n").starts_with("ERR 1 "));
    lock.busy = false;

    CHECK(t.type("wifi set a b  ; why\n") == "specific:a b\n");
    CHECK(t.type("  ; nothing\n") == "");
    CHECK(t.type("config import ; next comes JSON\n").starts_with("Paste"));
    CHECK(t.type("{\"name\": \"a;b\"}\n") == "");
    CHECK(t.type("END ; done\n") == "imported\n" && t.backend.last == "{\"name\": \"a;b\"}\n");
    CHECK(t.type("exit ; bye\n") == "OK command mode\n" && !t.cli);
    t.cli = true;

    /* Import: nothing is locked or run until END. */
    CHECK(t.type("config import\n").starts_with("Paste"));
    CHECK(t.type("{\nexit\n}\n") == "" && !lock.held && t.cli);
    CHECK(t.type("END\n") == "imported\n" && t.backend.last == "{\nexit\n}\n");
    t.type("config import\n{\n");
    CHECK(t.type("CANCEL\n") == "Cancelled\n");
    t.type("config import\n");
    const std::string long_line = std::string(kMaxLine, 'x') + "\n";
    t.type(long_line + long_line + long_line);
    CHECK(t.type("END\n") == "ERR input too long\n");

    struct NoWrite final : Authorizer {
        bool may_run(InterfaceId, CommandId) override { return false; }
    } no_write;
    Terminal denied(registry, no_write);
    denied.cli = true;
    CHECK(denied.type("config import\n").starts_with("ERR 3 "));
    CHECK(denied.type("wifi set x\n").starts_with("ERR 3 "));
    CHECK(denied.type("exit\n") == "OK command mode\n");

    CHECK(t.type("exit\n") == "OK command mode\n" && !t.cli);
    CHECK(t.type("100\n") == "OK hi\n");

    Terminal echoing(registry, auth, true);
    CHECK(echoing.type("10x\b0\r\n") == "10x\b \b0\nOK hi\n");

    /* Two interfaces do not share input or mode. */
    Terminal a(registry, auth), b(registry, auth);
    a.type("1");
    a.cli = false;
    b.cli = true;
    CHECK(b.type("wifi x\n") == "general:x\n" && a.type("00\n") == "OK hi\n");
}

/* Every line entered in CLI mode counts as activity, not only those that need
 * a permission: otherwise a user reading help is logged out. */
static void test_cli_lines_keep_the_login()
{
    struct Counting final : Authorizer {
        int kept = 0;
        bool may_run(InterfaceId, CommandId) override { return true; }
        void keep_alive(InterfaceId) override { kept++; }
    } auth;
    CommandRegistry registry;
    Terminal terminal(registry, auth);
    terminal.type("998\n");
    CHECK(auth.kept == 0);              /* command mode is unchanged */
    terminal.cli = true;
    terminal.type("no such command\r\n");
    CHECK(auth.kept == 1);              /* CR LF is one line */
    terminal.type("\n");
    terminal.type("config import\n");
    terminal.type("{\n");
    terminal.type("CANCEL\n");
    terminal.type("exit\n");
    CHECK(auth.kept == 6);
}

static void test_arrow_keys_are_ignored()
{
    AllowAll auth;
    CommandRegistry registry;
    CHECK(registry.add_cli("show", [](InterfaceId, std::string_view args) {
        return CommandResult::success("[" + std::string(args) + "]\n");
    }) == CliRegisterError::None);
    Terminal terminal(registry, auth, true);
    terminal.cli = true;
    /* Arrows, application mode arrows, Delete, Ctrl+Right, F1: no echo either. */
    CHECK(terminal.type("\x1b[A\x1b[Bsh\x1b[D\x1b[Cow\x1bOA\x1b[3~ a\x1b[1;5C\x1bOPb\n") ==
          "show ab\n[ ab]\n");
    /* Split across reads. */
    CHECK(terminal.type("show\x1b") == "show");
    CHECK(terminal.type("[") == "" && terminal.type("A") == "");
    CHECK(terminal.type("\n") == "\n[]\n");
    /* The Escape key alone, or a cut off sequence, does not eat what follows. */
    CHECK(terminal.type("\x1bshow 1\n") == "show 1\n[ 1]\n");
    CHECK(terminal.type("show\x1b[\r\n") == "show\n[]\n");
    CHECK(terminal.type("show [A]\n") == "show [A]\n[ [A]]\n");
}

/* Terminals send BS (0x08) or DEL (0x7f). Both must work in both modes. */
static void test_backspace()
{
    AllowAll auth;
    CommandRegistry registry;
    registry.add({100, "hello", [](InterfaceId, std::string_view args) {
                      return CommandResult::success("hi" + std::string(args));
                  }});
    CHECK(registry.add_cli("show", [](InterfaceId, std::string_view args) {
        return CommandResult::success("[" + std::string(args) + "]\n");
    }) == CliRegisterError::None);

    for (const bool cli : {false, true}) {
        Terminal t(registry, auth, true);
        t.cli = cli;
        const std::string typed = cli ? "show ab" : "100ab";
        const std::string reply = cli ? "[ ac]\n" : "OK hiac\n";
        for (const char *key : {"\b", "\x7f"}) {
            /* One character is removed, and erased from the screen. */
            CHECK(t.type(typed + key + "c\n") ==
                  typed + "\b \bc\n" + reply);
        }
        /* Several in a row, split across reads, back into the command itself. */
        CHECK(t.type(cli ? "shxx" : "1xx") == (cli ? "shxx" : "1xx"));
        CHECK(t.type("\b") == "\b \b" && t.type("\x7f") == "\b \b");
        CHECK(t.type(cli ? "ow\n" : "00\n") ==
              (cli ? "ow\n[]\n" : "00\nOK hi\n"));
        /* On an empty line there is nothing to erase, so not even the prompt. */
        CHECK(t.type("\b\x7f\b") == "");
        CHECK(t.type(cli ? "show\n" : "100\n") ==
              (cli ? "show\n[]\n" : "100\nOK hi\n"));
    }
}

static void test_prompts_and_timeout_notice()
{
    struct Expiring final : Authorizer {
        bool expired = false;
        bool may_run(InterfaceId, CommandId) override { return true; }
        bool take_timeout(InterfaceId) override { return std::exchange(expired, false); }
    } auth;
    CommandRegistry registry;
    Terminal t(registry, auth, true);
    t.session.start();
    CHECK(t.out == "> ");
    t.type("\r\n");
    CHECK(t.prompt == "> ");             /* one for CR LF */
    t.cli = true;
    t.type("\n");
    CHECK(t.prompt == "# ");
    t.type("config import\n");
    CHECK(t.prompt.empty());             /* none while pasting */
    t.type("CANCEL\n");
    CHECK(t.prompt == "# ");
    t.type("exit\n");
    CHECK(t.prompt == "> ");

    t.out.clear();
    t.session.poll();
    CHECK(t.out.empty());
    t.type("10");
    auth.expired = true;
    t.out.clear();
    t.session.poll();
    CHECK(t.out == "\nLogged out: idle timeout\n> 10");
    t.out.clear();
    t.session.poll();
    CHECK(t.out.empty());               /* said once */

    t.cli = true;
    auth.expired = true;                /* not yet polled: said before the reply */
    CHECK(t.type("\n").starts_with("\nLogged out: idle timeout. Type exit"));
}

static void test_telnet_filter()
{
    TelnetFilter filter;
    std::string reply;
    CHECK(filter.filter("abc", reply) == "abc" && reply.empty());
    /* DO ECHO, WILL NAWS, then a subnegotiation, split across reads. */
    CHECK(filter.filter("1\xff\xfd", reply) == "1");
    CHECK(filter.filter("\x01" "0\xff\xfb\x1f\xff\xfa\x1f", reply) == "0");
    CHECK(filter.filter("zz\xff\xf0" "0", reply) == "0");
    CHECK(reply == "\xff\xfc\x01\xff\xfe\x1f");
    reply.clear();
    CHECK(filter.filter("\xff\xfc\x01\xff\xfe\x01\xff\xf1", reply) == "" && reply.empty());
    CHECK(filter.filter("\xff\xff", reply) == "\xff");
}

int main()
{
    test_session();
    test_cli_lines_keep_the_login();
    test_arrow_keys_are_ignored();
    test_backspace();
    test_prompts_and_timeout_notice();
    test_telnet_filter();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
