#include "intents.h"

#include "keystrokes.h"

#include <algorithm>
#include <cctype>

namespace core::hid {

namespace {

struct Pattern {
    Aim aim;
    const char* needle;     // lowercase; matched against the transcript
    const char* chip;
    const char* sentence;
    int weight;
};

// Order matters only for reading: the first match of each (aim, chip) is kept.
constexpr Pattern kPatterns[] = {
    // --- getting a command line
    {Aim::CommandLine, "[gui+r]", "Run box", "It pressed the Windows shortcut that opens the Run box, where one line can start anything.", 2},
    {Aim::CommandLine, "[gui+x]", "Admin menu", "It pressed the Windows shortcut that opens the power-user menu, which has a terminal on it.", 2},
    {Aim::CommandLine, "[ctrl+alt+t]", "Terminal", "It pressed the shortcut that opens a terminal on most Linux desktops.", 2},
    {Aim::CommandLine, "[gui+space]", "Spotlight", "It pressed the Mac shortcut that opens Spotlight, where typing a name starts a program.", 2},
    {Aim::CommandLine, "powershell", "PowerShell", "It typed powershell, the Windows shell that can reach the network and the whole system.", 2},
    {Aim::CommandLine, "pwsh", "PowerShell", "It typed pwsh, the cross-platform PowerShell.", 2},
    {Aim::CommandLine, "cmd.exe", "Command prompt", "It typed cmd.exe, the Windows command prompt.", 1},
    {Aim::CommandLine, "terminal", "Terminal", "It typed the name of a terminal program.", 1},
    {Aim::CommandLine, "/bin/sh", "Shell", "It called a shell by its path.", 1},
    {Aim::CommandLine, "/bin/bash", "Shell", "It called a shell by its path.", 1},
    {Aim::CommandLine, "osascript", "Mac scripting", "It called osascript, which runs AppleScript on a Mac.", 2},

    // --- keeping out of sight
    {Aim::Hiding, "-w hidden", "Hidden window", "It asked for the window to be hidden, so nobody would see the shell open.", 2},
    {Aim::Hiding, "-windowstyle hidden", "Hidden window", "It asked for the window to be hidden, so nobody would see the shell open.", 2},
    {Aim::Hiding, "-enc", "Encoded command", "It passed its command encoded, which keeps it out of plain sight.", 2},
    {Aim::Hiding, "-encodedcommand", "Encoded command", "It passed its command encoded, which keeps it out of plain sight.", 2},
    {Aim::Hiding, "frombase64string", "Encoded command", "It decoded text it had hidden as base64 and ran that.", 2},
    {Aim::Hiding, "base64 -d", "Encoded command", "It decoded text it had hidden as base64 and ran that.", 2},
    {Aim::Hiding, "-nop", "No profile", "It told PowerShell to skip the user's profile, so nothing of theirs would get in the way.", 1},
    {Aim::Hiding, "-noprofile", "No profile", "It told PowerShell to skip the user's profile, so nothing of theirs would get in the way.", 1},
    {Aim::Hiding, "-ep bypass", "Policy bypass", "It told PowerShell to ignore the rule about which scripts may run.", 2},
    {Aim::Hiding, "-executionpolicy bypass", "Policy bypass", "It told PowerShell to ignore the rule about which scripts may run.", 2},
    {Aim::Hiding, "start /min", "Hidden window", "It asked for the window to start minimised.", 1},

    // --- fetching something and running it
    {Aim::Fetching, "invoke-webrequest", "Downloads", "It fetched something over the network with PowerShell.", 2},
    {Aim::Fetching, "downloadstring", "Downloads and runs", "It fetched a script straight into memory, where nothing scans it on the way.", 2},
    {Aim::Fetching, "downloadfile", "Downloads", "It fetched a file over the network.", 2},
    {Aim::Fetching, "net.webclient", "Downloads", "It used PowerShell's web client to fetch something.", 2},
    {Aim::Fetching, "iex", "Runs what it fetched", "It ran text as a command, which is how a fetched script gets executed.", 2},
    {Aim::Fetching, "invoke-expression", "Runs what it fetched", "It ran text as a command, which is how a fetched script gets executed.", 2},
    {Aim::Fetching, "iwr ", "Downloads", "It fetched something over the network with PowerShell.", 2},
    {Aim::Fetching, "curl ", "Downloads", "It fetched something over the network.", 1},
    {Aim::Fetching, "wget ", "Downloads", "It fetched something over the network.", 1},
    {Aim::Fetching, "| sh", "Runs what it fetched", "It piped what it fetched straight into a shell.", 2},
    {Aim::Fetching, "|sh", "Runs what it fetched", "It piped what it fetched straight into a shell.", 2},
    {Aim::Fetching, "| bash", "Runs what it fetched", "It piped what it fetched straight into a shell.", 2},
    {Aim::Fetching, "|bash", "Runs what it fetched", "It piped what it fetched straight into a shell.", 2},
    {Aim::Fetching, "certutil -urlcache", "Downloads", "It used certutil, a certificate tool, to fetch a file: a way round programs that watch browsers.", 2},
    {Aim::Fetching, "bitsadmin", "Downloads", "It used the Windows background transfer service to fetch a file.", 2},
    {Aim::Fetching, "mshta", "Runs remote code", "It called mshta, which runs a page from the network as a program.", 2},
    {Aim::Fetching, "regsvr32 /i:", "Runs remote code", "It called regsvr32 in the way that fetches and runs code from a URL.", 2},

    // --- making itself run again
    {Aim::Staying, "schtasks /create", "Scheduled task", "It made a scheduled task, so it would run again without the stick.", 2},
    {Aim::Staying, "new-scheduledtask", "Scheduled task", "It made a scheduled task, so it would run again without the stick.", 2},
    {Aim::Staying, "currentversion\\run", "Startup entry", "It wrote to the part of the registry that starts programs at login.", 2},
    {Aim::Staying, "startup", "Startup entry", "It aimed at the startup folder, which runs what is in it at login.", 1},
    {Aim::Staying, "crontab", "Scheduled job", "It touched crontab, which runs commands on a timer.", 2},
    {Aim::Staying, "authorized_keys", "Login key", "It aimed at the file that decides who may log in over SSH without a password.", 2},
    {Aim::Staying, "launchctl", "Login job", "It used launchctl, which starts things on a Mac at login.", 2},

    // --- turning protection off
    {Aim::Disarming, "set-mppreference", "Defender off", "It changed Microsoft Defender's settings.", 2},
    {Aim::Disarming, "add-mppreference -exclusionpath", "Defender blind spot", "It told Defender to stop looking at a folder.", 2},
    {Aim::Disarming, "disablerealtimemonitoring", "Defender off", "It turned off Defender's live scanning.", 2},
    {Aim::Disarming, "advfirewall set", "Firewall off", "It changed the Windows firewall.", 2},
    {Aim::Disarming, "bcdedit", "Boot settings", "It changed how Windows starts, which is how boot protections get weakened.", 2},
    {Aim::Disarming, "csrutil disable", "Mac protection off", "It tried to turn off System Integrity Protection on a Mac.", 2},

    // --- looking around
    {Aim::Looking, "whoami", "Who am I", "It asked which account it is running as.", 1},
    {Aim::Looking, "systeminfo", "Machine details", "It asked for the machine's details.", 1},
    {Aim::Looking, "ipconfig", "Network details", "It asked for the network settings.", 1},
    {Aim::Looking, "ifconfig", "Network details", "It asked for the network settings.", 1},
    {Aim::Looking, "net user", "Accounts", "It asked about the accounts on the machine.", 1},
    {Aim::Looking, "uname -a", "Machine details", "It asked what system it landed on.", 1},

    // --- a way back in
    {Aim::CallingHome, "/dev/tcp/", "Reverse shell", "It opened a connection the shell writes into: a way for someone else to type here.", 2},
    {Aim::CallingHome, "nc -e", "Reverse shell", "It pointed netcat at a shell: a way for someone else to type here.", 2},
    {Aim::CallingHome, "ncat ", "Reverse shell", "It called ncat, which is used to hand a shell to another machine.", 2},
    {Aim::CallingHome, "socat ", "Reverse shell", "It called socat, which is used to hand a shell to another machine.", 2},
    {Aim::CallingHome, "bash -i >&", "Reverse shell", "It opened an interactive shell pointed at the network.", 2},
    {Aim::CallingHome, "ssh-keygen", "Login key", "It made an SSH key.", 1},

    // --- taking things
    {Aim::Taking, "get-clipboard", "Clipboard", "It read the clipboard.", 2},
    {Aim::Taking, "compress-archive", "Packing files", "It packed files up, which is how a batch of them leaves.", 1},
    {Aim::Taking, "\\appdata\\", "User's files", "It went into the user's application data, where saved logins live.", 1},
    {Aim::Taking, "login.keychain", "Mac keychain", "It aimed at the Mac keychain, which holds saved passwords.", 2},
    {Aim::Taking, "shadow", "Password file", "It aimed at the file that holds password hashes.", 2},

    // --- covering up
    {Aim::Covering, "clear-history", "Clears history", "It cleared the record of what was typed.", 2},
    {Aim::Covering, "history -c", "Clears history", "It cleared the record of what was typed.", 2},
    {Aim::Covering, "wevtutil cl", "Clears logs", "It cleared Windows event logs.", 2},
    {Aim::Covering, "rm -rf", "Deletes", "It deleted files without asking.", 2},
};

std::string lower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

// The matched text as it was typed, with the line it sits on, bounded.
std::string quote_at(const std::string& text, std::size_t at, std::size_t len) {
    std::size_t from = text.rfind('\n', at);
    from = from == std::string::npos ? 0 : from + 1;
    std::size_t to = text.find('\n', at + len);
    to = to == std::string::npos ? text.size() : to;
    if (to - from > 72) {
        to = from + 72;
    }
    std::string q = text.substr(from, to - from);
    while (!q.empty() && (q.front() == ' ')) {
        q.erase(0, 1);
    }
    return q;
}

} // namespace

std::vector<Intent> intents_of(const std::string& text) {
    std::vector<Intent> out;
    const std::string hay = lower(text);
    for (const Pattern& p : kPatterns) {
        const std::size_t at = hay.find(p.needle);
        if (at == std::string::npos) {
            continue;
        }
        const bool have = std::any_of(out.begin(), out.end(), [&](const Intent& i) {
            return i.aim == p.aim && std::string(i.chip) == p.chip;
        });
        if (have || out.size() >= 12) {
            continue;
        }
        out.push_back({p.aim, p.chip, p.sentence,
                       quote_at(text, at, std::char_traits<char>::length(p.needle)), p.weight, at});
    }
    return out;
}

namespace {

struct ChordWords {
    const char* chord;
    const char* did;
    int weight;
};
constexpr ChordWords kChords[] = {
    {"[GUI+r]", "Opened the Run box, where one line starts anything", 2},
    {"[GUI+x]", "Opened the Windows power-user menu, which has a terminal on it", 2},
    {"[GUI+ ]", "Opened Spotlight on a Mac, where typing a name starts a program", 2},
    {"[CTRL+ALT+t]", "Opened a terminal, the Linux way", 2},
    {"[GUI+e]", "Opened a file window", 1},
    {"[CTRL+SHIFT+ENTER]", "Asked for that to run as administrator", 2},
    {"[ALT+y]", "Answered yes to a prompt it could not see", 2},
};

struct Clause {
    const char* chip;
    const char* words;      // lowercase first letter: it continues the clause before it
};
constexpr Clause kClauses[] = {
    {"PowerShell", "Started PowerShell"},
    {"Command prompt", "Started the Windows command prompt"},
    {"Terminal", "Started a terminal"},
    {"Shell", "Called a shell"},
    {"Mac scripting", "Ran AppleScript"},
    {"Admin menu", "Opened the power-user menu"},
    {"Hidden window", "with its window hidden"},
    {"Encoded command", "with its command encoded so nobody could read it"},
    {"No profile", "skipping the user's own settings"},
    {"Policy bypass", "with the rule about which scripts may run set aside"},
    {"Downloads", "Fetched something over the network"},
    {"Downloads and runs", "Fetched a script straight into memory"},
    {"Runs what it fetched", "Fetched a script and ran it"},
    {"Runs remote code", "Ran code straight off the network"},
    {"Scheduled task", "Made a scheduled task so it runs again"},
    {"Startup entry", "Set itself to start at login"},
    {"Scheduled job", "Added a job on a timer"},
    {"Login key", "Added a key that lets someone log in"},
    {"Login job", "Set itself to start at login"},
    {"Defender off", "Turned Defender's live scanning off"},
    {"Defender blind spot", "Gave Defender a folder to ignore"},
    {"Firewall off", "Changed the firewall"},
    {"Boot settings", "Changed how the machine starts"},
    {"Mac protection off", "Tried to turn a Mac protection off"},
    {"Who am I", "Asked who it was running as"},
    {"Machine details", "Asked what machine it had landed on"},
    {"Network details", "Asked for the network settings"},
    {"Accounts", "Asked about the accounts"},
    {"Reverse shell", "Opened a way back in for whoever sent it"},
    {"Clipboard", "Read the clipboard"},
    {"Packing files", "Packed files up"},
    {"User's files", "Went for the user's saved logins"},
    {"Mac keychain", "Went for the keychain, where passwords are kept"},
    {"Password file", "Read the file that holds the passwords"},
    {"Clears history", "Cleared the record of what was typed"},
    {"Clears logs", "Cleared the logs"},
    {"Deletes", "Deleted files"},
};

const char* clause_for(const char* chip) {
    for (const Clause& c : kClauses) {
        if (std::string(c.chip) == chip) {
            return c.words;
        }
    }
    return nullptr;
}

// The host in a line, if it typed one. Only what is there: nothing resolved.
std::string host_in(const std::string& line) {
    static const char* marks[] = {"http://", "https://", "ftp://", "//"};
    for (const char* m : marks) {
        const std::size_t at = line.find(m);
        if (at == std::string::npos) {
            continue;
        }
        std::size_t from = at + std::char_traits<char>::length(m);
        std::size_t to = from;
        while (to < line.size() && line[to] != '/' && line[to] != '\'' && line[to] != '"' && line[to] != ' ' &&
               line[to] != ')' && line[to] != '\\') {
            ++to;
        }
        if (to > from && to - from <= 72 && line.find('.', from) < to) {
            return line.substr(from, to - from);
        }
    }
    return {};
}

} // namespace

std::vector<std::string> hosts_of(const std::string& text) {
    std::vector<std::string> out;
    std::size_t from = 0;
    while (from <= text.size() && out.size() < 4) {
        const std::size_t to = text.find('\n', from);
        const std::string line = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
        const std::string h = host_in(line);
        if (!h.empty() && std::find(out.begin(), out.end(), h) == out.end()) {
            out.push_back(h);
        }
        if (to == std::string::npos) {
            break;
        }
        from = to + 1;
    }
    return out;
}

Aimed aimed_at(const std::string& text) {
    const std::string hay = lower(text);
    auto any = [&](std::initializer_list<const char*> marks) {
        for (const char* m : marks) {
            if (hay.find(m) != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    const bool win = any({"[gui+r]", "[gui+x]", "powershell", "cmd.exe", "schtasks", "certutil", "bitsadmin",
                          "reg add", "c:\\", "mshta", "wevtutil", "-mppreference", "advfirewall"});
    const bool mac = any({"[gui+ ]", "osascript", "launchctl", "login.keychain", "open -a", "csrutil", "/applications/"});
    const bool lin = any({"[ctrl+alt+t]", "/dev/tcp/", "crontab", "/etc/shadow", "apt-get", "/bin/bash", "uname -a",
                          "authorized_keys"});
    const int count = (win ? 1 : 0) + (mac ? 1 : 0) + (lin ? 1 : 0);
    if (count > 1) {
        return Aimed::Several;
    }
    if (win) return Aimed::Windows;
    if (mac) return Aimed::Mac;
    if (lin) return Aimed::Linux;
    return Aimed::Unknown;
}

const char* aimed_name(Aimed a) {
    switch (a) {
        case Aimed::Windows: return "Windows";
        case Aimed::Mac: return "a Mac";
        case Aimed::Linux: return "Linux";
        case Aimed::Several: return "more than one system";
        case Aimed::Unknown: break;
    }
    return "nothing this app recognises";
}

std::vector<Step> steps_of(const std::string& text) {
    std::vector<Step> out;
    std::string line;
    auto flush_line = [&]() {
        // A line it ran: describe it by the heaviest thing in it, and name the
        // host if it typed one.
        std::string trimmed = line;
        while (!trimmed.empty() && trimmed.front() == ' ') {
            trimmed.erase(0, 1);
        }
        while (!trimmed.empty() && trimmed.back() == ' ') {
            trimmed.pop_back();
        }
        line.clear();
        if (trimmed.empty() || out.size() >= 16) {
            return;
        }
        std::vector<Intent> found = intents_of(trimmed);
        Step s;
        s.raw = trimmed.size() > 96 ? trimmed.substr(0, 93) + "..." : trimmed;
        if (found.empty()) {
            s.did = "Typed a line this app does not know";
            s.weight = 0;
            out.push_back(std::move(s));
            return;
        }
        // In the order it typed them, one clause each, three at most: that is
        // the line as a person would describe it.
        std::sort(found.begin(), found.end(), [](const Intent& a, const Intent& b) { return a.at < b.at; });
        // One clause for each thing the line was for, the strongest of each,
        // in the order it was typed. More than three and a step stops being
        // readable, which is the only thing this list is for.
        std::vector<const Intent*> chosen;
        for (const Intent& i : found) {
            s.weight = i.weight > s.weight ? i.weight : s.weight;
            if (!clause_for(i.chip)) {
                continue;
            }
            auto same = std::find_if(chosen.begin(), chosen.end(),
                                     [&](const Intent* c) { return c->aim == i.aim; });
            if (same == chosen.end()) {
                chosen.push_back(&i);
            } else if (i.weight > (*same)->weight) {
                *same = &i;
            }
        }
        std::stable_sort(chosen.begin(), chosen.end(),
                         [](const Intent* a, const Intent* b) { return a->at < b->at; });
        if (chosen.size() > 3) {
            chosen.resize(3);
        }
        std::vector<const char*> clauses;
        for (const Intent* i : chosen) {
            clauses.push_back(clause_for(i->chip));
        }
        for (std::size_t i = 0; i < clauses.size(); ++i) {
            const std::string words = clauses[i];
            const bool continues = !words.empty() && std::islower(static_cast<unsigned char>(words[0]));
            if (i == 0) {
                s.did = words;
                if (continues) {
                    s.did[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s.did[0])));
                }
            } else if (continues) {
                s.did += " " + words;
            } else {
                s.did += ", then " + std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(words[0])))) +
                         words.substr(1);
            }
        }
        if (s.did.empty()) {
            s.did = found.front().sentence;
        }
        const std::string h = host_in(trimmed);
        if (!h.empty()) {
            s.did += ", reaching for " + h;
        }
        out.push_back(std::move(s));
    };

    for (std::size_t i = 0; i < text.size() && out.size() < 16; ++i) {
        if (text[i] == '[') {
            const std::size_t end = text.find(']', i);
            if (end == std::string::npos) {
                break;
            }
            flush_line();
            const std::string chord = text.substr(i, end - i + 1);
            Step s;
            s.raw = chord;
            s.did = "Pressed " + chord.substr(1, chord.size() - 2);
            s.weight = 1;
            for (const ChordWords& c : kChords) {
                if (chord == c.chord) {
                    s.did = c.did;
                    s.weight = c.weight;
                    break;
                }
            }
            if (out.size() < 16) {
                out.push_back(std::move(s));
            }
            i = end;
            continue;
        }
        if (text[i] == '\n') {
            flush_line();
            continue;
        }
        if (line.size() < 4096) {
            line += text[i];
        }
    }
    flush_line();
    return out;
}

std::string aims_sentence(const std::vector<Intent>& intents) {
    std::vector<const char*> parts;
    auto add = [&](Aim a, const char* words) {
        if (std::any_of(intents.begin(), intents.end(), [&](const Intent& i) { return i.aim == a; }) &&
            parts.size() < 4) {
            parts.push_back(words);
        }
    };
    add(Aim::CommandLine, "open a command line");
    add(Aim::Hiding, "keep it out of sight");
    add(Aim::Fetching, "fetch something and run it");
    add(Aim::CallingHome, "open a way back in");
    add(Aim::Disarming, "turn a protection off");
    add(Aim::Staying, "make itself run again later");
    add(Aim::Taking, "take what is on the machine");
    add(Aim::Looking, "find out where it is");
    add(Aim::Covering, "clear the traces");
    if (parts.empty()) {
        return {};
    }
    std::string s;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) {
            s += i + 1 == parts.size() ? " and " : ", ";
        }
        s += parts[i];
    }
    return s;
}

} // namespace core::hid
