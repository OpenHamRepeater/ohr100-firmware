/* Turns what the logger prints into whole, plain lines. */
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace diagnostics {

/* Longer lines are split. Keeps a UDP datagram within one Ethernet frame. */
inline constexpr size_t kMaxLogLine = 512;

class LineAssembler {
public:
    /* Gets each line, ending in "\n". */
    using Emit = std::function<void(std::string_view)>;

    /* text may be part of a line (the Wi-Fi driver logs in pieces) or several.
     * Colour codes and CR are removed, even when split between calls. */
    void feed(std::string_view text, const Emit &emit);

private:
    enum class Escape { None, Started, Csi };
    Escape escape_ = Escape::None;
    std::string line_;
};

}  // namespace diagnostics
