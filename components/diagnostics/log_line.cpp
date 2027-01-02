#include "log_line.hpp"

namespace diagnostics {

void LineAssembler::feed(std::string_view text, const Emit &emit)
{
    for (const char c : text) {
        if (c == 0x1b) {
            escape_ = Escape::Started;
            continue;
        }
        if (escape_ == Escape::Started) {
            escape_ = c == '[' ? Escape::Csi : Escape::None;
            continue;
        }
        if (escape_ == Escape::Csi) {
            if (c >= 0x40 && c <= 0x7e) {
                escape_ = Escape::None;
            }
            continue;
        }
        if (c == '\r' || c == '\0') {
            continue;
        }
        if (c != '\n') {
            line_ += c;
        }
        if (c == '\n' || line_.size() >= kMaxLogLine - 1) {
            if (!line_.empty()) {
                line_ += '\n';
                emit(line_);
                line_.clear();
            }
        }
    }
}

}  // namespace diagnostics
