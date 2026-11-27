#pragma once

#include <imgui.h>

#include <algorithm>

// Slider + typeable number box to its right. Same signatures as ImGui::SliderFloat/Int.
// Returns true while dragging the slider, or once a typed value is committed
// (Enter or clicking away). Typed values are clamped to [lo, hi].
namespace ui {

constexpr float kBoxWidth = 70.0f;

inline bool SliderFloat(const char* label, float* v, float lo, float hi,
                        const char* fmt = "%.3f", ImGuiSliderFlags flags = 0) {
    ImGui::PushID(label);
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float total = ImGui::CalcItemWidth();

    ImGui::SetNextItemWidth(std::max(40.0f, total - kBoxWidth - spacing));
    bool changed = ImGui::SliderFloat("##slider", v, lo, hi, fmt, flags);

    ImGui::SameLine(0.0f, spacing);
    ImGui::SetNextItemWidth(kBoxWidth);
    ImGui::InputFloat("##value", v, 0.0f, 0.0f, fmt);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        *v = std::clamp(*v, lo, hi);
        changed = true;
    }

    ImGui::SameLine(0.0f, spacing);
    ImGui::TextUnformatted(label);
    ImGui::PopID();
    return changed;
}

inline bool SliderInt(const char* label, int* v, int lo, int hi) {
    ImGui::PushID(label);
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float total = ImGui::CalcItemWidth();

    ImGui::SetNextItemWidth(std::max(40.0f, total - kBoxWidth - spacing));
    bool changed = ImGui::SliderInt("##slider", v, lo, hi);

    ImGui::SameLine(0.0f, spacing);
    ImGui::SetNextItemWidth(kBoxWidth);
    ImGui::InputInt("##value", v, 0, 0);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        *v = std::clamp(*v, lo, hi);
        changed = true;
    }

    ImGui::SameLine(0.0f, spacing);
    ImGui::TextUnformatted(label);
    ImGui::PopID();
    return changed;
}

} // namespace ui
