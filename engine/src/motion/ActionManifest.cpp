#include "agi/motion/ActionManifest.hpp"

#include <charconv>
#include <cmath>
#include <format>

namespace agi::motion {

namespace {

// Splits a line into words; a "quoted string" is one word. '#' starts a comment.
[[nodiscard]] std::vector<std::string> words(std::string_view line) {
    std::vector<std::string> out;
    usize i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= line.size() || line[i] == '#') break;
        if (line[i] == '"') {
            const usize end = line.find('"', i + 1);
            if (end == std::string_view::npos) {
                out.emplace_back(line.substr(i + 1));
                break;
            }
            out.emplace_back(line.substr(i + 1, end - i - 1));
            i = end + 1;
            continue;
        }
        usize j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r') ++j;
        out.emplace_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}

[[nodiscard]] bool number(const std::string& s, f32& v) {
    const char* b = s.data();
    const char* e = s.data() + s.size();
    const auto r = std::from_chars(b, e, v);
    return r.ec == std::errc{} && r.ptr == e && std::isfinite(v);
}

[[nodiscard]] i32 phaseOf(std::string_view name) {
    if (name == "enter") return static_cast<i32>(ActionPhase::Enter);
    if (name == "active") return static_cast<i32>(ActionPhase::Active);
    if (name == "recover") return static_cast<i32>(ActionPhase::Recover);
    if (name == "hold") return static_cast<i32>(ActionPhase::Hold);
    if (name == "exit") return static_cast<i32>(ActionPhase::Exit);
    return -1;
}

} // namespace

bool isActionRegion(std::string_view name) noexcept {
    return name == "none" || name == "arms" || name == "off_arm" || name == "torso" || name == "upper_body" ||
           name == "dominant_hand" || name == "full_body";
}

bool parseActionManifest(std::string_view text, std::vector<ActionClipSpec>& out, std::string* error) {
    std::vector<ActionClipSpec> parsed;
    const auto fail = [&](u32 line, const std::string& why) {
        if (error) *error = std::format("actions line {}: {}", line, why);
        return false;
    };
    ActionClipSpec current{};
    bool open = false;
    u32 lineNo = 0;
    usize pos = 0;
    while (pos <= text.size()) {
        const usize nl = text.find('\n', pos);
        const std::string_view line = text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        ++lineNo;
        const std::vector<std::string> w = words(line);
        if (w.empty()) continue;
        const std::string& key = w[0];
        if (key == "action") {
            if (open) return fail(lineNo, "'action' inside a block (missing 'end')");
            if (w.size() != 2) return fail(lineNo, "action NAME");
            current = {};
            current.action = w[1];
            current.line = lineNo;
            open = true;
            continue;
        }
        if (!open) return fail(lineNo, std::format("'{}' outside an action block", key));
        if (key == "end") {
            if (current.clip.empty() || current.rig.empty() || !(current.duration > 0.0f) || current.license.empty() ||
                current.source.empty())
                return fail(current.line, std::format("action '{}' needs clip, rig, duration, source and license", current.action));
            bool any = false;
            for (const ClipWindow& win : current.windows) any |= win.valid();
            if (!any) return fail(current.line, std::format("action '{}' has no window", current.action));
            parsed.push_back(std::move(current));
            open = false;
            continue;
        }
        const auto one = [&](std::string& field) {
            if (w.size() != 2) return fail(lineNo, std::format("{} VALUE", key));
            field = w[1];
            return true;
        };
        const auto real = [&](f32& field) {
            if (w.size() != 2 || !number(w[1], field)) return fail(lineNo, std::format("{} NUMBER", key));
            return true;
        };
        if (key == "clip") {
            if (!one(current.clip)) return false;
        } else if (key == "rig") {
            if (!one(current.rig)) return false;
        } else if (key == "duration") {
            if (!real(current.duration) || !(current.duration > 0.0f)) return fail(lineNo, "duration must be > 0");
        } else if (key == "mode") {
            std::string m;
            if (!one(m)) return false;
            if (m != "one_shot" && m != "loop") return fail(lineNo, "mode one_shot | loop");
            current.loop = m == "loop";
        } else if (key == "window") {
            f32 a = 0.0f, b = 0.0f;
            const i32 p = w.size() == 4 ? phaseOf(w[1]) : -1;
            if (p < 0 || !number(w[2], a) || !number(w[3], b)) return fail(lineNo, "window enter|active|recover|hold|exit START END");
            if (!(a >= 0.0f) || !(b >= a) || (current.duration > 0.0f && b > current.duration + 1.0e-4f))
                return fail(lineNo, std::format("window {} {} {} is not inside the clip (0..{})", w[1], a, b, current.duration));
            current.windows[static_cast<usize>(p)] = {a, b};
        } else if (key == "override" || key == "additive") {
            std::string r;
            if (!one(r)) return false;
            if (!isActionRegion(r)) return fail(lineNo, std::format("unknown region '{}'", r));
            (key == "override" ? current.overrideRegion : current.additiveRegion) = r;
        } else if (key == "reference") {
            if (w.size() == 3) {
                current.referenceClip = w[1];
                if (!number(w[2], current.referenceTime)) return fail(lineNo, "reference [CLIP] TIME");
            } else if (!real(current.referenceTime)) {
                return false;
            }
        } else if (key == "additive_weight") {
            if (!real(current.additiveWeight) || current.additiveWeight < 0.0f || current.additiveWeight > 1.0f)
                return fail(lineNo, "additive_weight in [0, 1]");
        } else if (key == "hold_rate") {
            if (!real(current.holdRate) || !(current.holdRate > 0.0f)) return fail(lineNo, "hold_rate must be > 0");
        } else if (key == "contacts") {
            if (!one(current.contacts)) return false;
            if (current.contacts != "locomotion" && current.contacts != "none") return fail(lineNo, "contacts locomotion | none");
        } else if (key == "facing") {
            if (!one(current.facing)) return false;
        } else if (key == "equipment") {
            if (!one(current.equipment)) return false;
        } else if (key == "grip") {
            if (!one(current.grip)) return false;
        } else if (key == "source") {
            if (!one(current.source)) return false;
        } else if (key == "license") {
            if (!one(current.license)) return false;
        } else {
            return fail(lineNo, std::format("unknown key '{}'", key));
        }
    }
    if (open) return fail(current.line, std::format("action '{}' has no 'end'", current.action));
    out = std::move(parsed);
    return true;
}

} // namespace agi::motion
