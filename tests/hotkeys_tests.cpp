#include "hotkeys.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace dirt_town_tobii;

namespace {
int checked = 0;
void check(bool condition, const char* reason) {
    ++checked;
    if (!condition) { std::cerr << "FAILED: " << reason << '\n'; std::exit(1); }
}

ControllerState stick(const std::string& id) {
    ControllerState result;
    result.device_id = id;
    result.name = "VIRPIL Constellation Alpha Prime";
    result.connected = true;
    result.button_count = 128;
    result.pov_count = 4;
    return result;
}
} // namespace

int main() {
    const std::string left = "{12345678-abcd-1234-5678-123456789abc}";
    const std::string right = "{87654321-abcd-1234-5678-123456789abc}";
    check(parse_binding("120")->key == 120, "legacy F9 parses");
    check(parse_binding("121")->key == 121, "legacy F10 parses");
    check(parse_binding("0")->kind == BindingKind::None, "legacy zero disables");
    check(parse_binding(" none ")->kind == BindingKind::None, "none and whitespace");
    check(parse_binding("key:122:2")->modifiers == ModifierCtrl, "Ctrl+F11 modifier");
    check(!parse_binding("key:120:16"), "reject unknown modifier bits");
    check(!parse_binding("key:256:0"), "reject virtual key overflow");
    check(!parse_binding("key:17:0"), "reject bare modifier as main key");
    check(!parse_binding("key:-1:0"), "reject negative key");
    check(!parse_binding("key:120:0:extra"), "reject extra fields");
    check(!parse_binding("key:120x:0"), "reject numeric garbage");
    check(!parse_binding("999999999999999999999999999999"), "reject numeric overflow");
    check(!parse_binding("joy:0:button:1"), "do not bind by device index");
    check(!parse_binding("joy:{xxxxxxxx-abcd-1234-5678-123456789abc}:button:1"), "reject malformed GUID");
    check(!parse_binding("joy:" + left + ":button:128"), "reject too many buttons");
    check(!parse_binding("joy:" + left + ":pov:4:0"), "reject too many hats");
    check(!parse_binding("joy:" + left + ":pov:0:8"), "reject invalid hat direction");
    check(parse_binding("joy:{12345678-ABCD-1234-5678-123456789ABC}:button:0")->device_id == left,
        "GUID normalization");
    const auto button = *parse_binding("joy:" + left + ":button:127");
    const auto pov = *parse_binding("joy:" + right + ":pov:3:7");
    for (const auto& binding : {InputBinding{}, *parse_binding("120"), *parse_binding("key:75:7"), button, pov}) {
        check(parse_binding(serialize_binding(binding)) == binding, "binding round trip");
    }

    InputSnapshot input;
    input.controllers = {stick(right), stick(left)}; // deliberately reversed enumeration
    input.controllers[0].buttons[127] = true;
    check(!binding_down(button, input), "other same-model stick does not fire binding");
    input.controllers[1].buttons[127] = true;
    check(binding_down(button, input), "matching instance fires regardless of order");
    input.controllers[1].connected = false;
    check(!binding_down(button, input), "disconnected instance never fires");
    input.controllers[0].pov_directions[3] = 7;
    check(binding_down(pov, input), "exact 8-way POV binding");
    input.controllers[0].pov_directions[3] = 0;
    check(!binding_down(pov, input), "neighboring POV direction distinct");
    const auto chord = *parse_binding("key:75:7");
    input.keys[75] = true;
    input.keys[0xA0] = true;
    input.keys[0xA3] = true;
    input.keys[0x12] = true;
    check(binding_down(chord, input), "Ctrl Alt Shift chord recognized");
    input.keys[0x5B] = true;
    check(!binding_down(chord, input), "extra modifier does not fire chord");
    input.keys[0x5B] = false;
    check(binding_display(chord) == "Ctrl + Alt + Shift + K", "friendly chord label");
    check(binding_display(button, &input).find("Button 128") != std::string::npos, "one-based button display");
    check(binding_display(button, &input).find("12345678") != std::string::npos, "stick identifier shown");
    check(binding_display(pov, &input).find("87654321") != std::string::npos, "same-model sticks distinguished");

    BindingEdge edge;
    check(!edge.update(true, true), "held input at initialization disarmed");
    check(!edge.update(false, true), "release arms");
    check(edge.update(true, true), "new press fires once");
    check(!edge.update(true, true), "holding does not repeat");
    check(!edge.update(false, true), "release not an action");
    check(!edge.update(true, false), "background never fires");
    check(!edge.update(true, true), "held key on foreground return suppressed");
    check(!edge.update(false, true), "release after foreground return");
    check(edge.update(true, true), "new foreground press works");
    edge.reset();
    check(!edge.update(true, true), "rebinding held button disarms");

    BindingCapture capture;
    InputSnapshot capture_input;
    capture_input.keys[0x11] = true;
    capture_input.keys[122] = true; // Ctrl F11 opens menu
    capture.begin(capture_input);
    check(capture.advance(capture_input).status == CaptureStatus::Waiting, "menu opening chord ignored");
    capture_input.keys[122] = false;
    capture_input.keys[0x11] = false;
    capture.advance(capture_input);
    capture_input.keys[0xA1] = true;
    capture.advance(capture_input);
    capture_input.keys[0xA2] = true;
    capture.advance(capture_input);
    capture_input.keys[119] = true;
    const auto captured = capture.advance(capture_input);
    check(captured.status == CaptureStatus::Captured, "capture main key after modifiers");
    check(captured.binding.key == 119 && captured.binding.modifiers == (ModifierCtrl | ModifierShift),
        "captured exact modifier chord");
    capture.begin(capture_input);
    capture_input.keys[0x1B] = true;
    check(capture.advance(capture_input).status == CaptureStatus::Cancelled, "Escape cancels capture");

    capture_input = {};
    capture.begin(capture_input);
    capture_input.keys[1] = true;
    check(capture.advance(capture_input).status == CaptureStatus::Waiting, "UI left-click does not bind Cancel button");
    capture_input.keys[1] = false;
    capture.advance(capture_input);
    capture_input.keys[5] = true;
    check(capture.advance(capture_input).status == CaptureStatus::Captured, "extra mouse button can still be captured");

    capture_input = {};
    capture_input.controllers = {stick(right), stick(left)};
    capture_input.controllers[0].buttons[0] = true;
    capture.begin(capture_input);
    check(capture.advance(capture_input).status == CaptureStatus::Waiting, "initial held joystick button ignored");
    capture_input.controllers[0].buttons[0] = false;
    capture.advance(capture_input);
    capture_input.controllers[1].buttons[4] = true;
    const auto captured_joy = capture.advance(capture_input);
    check(captured_joy.status == CaptureStatus::Captured && captured_joy.binding.device_id == left &&
        captured_joy.binding.index == 4, "capture preserves actual left stick identity");

    capture_input.controllers[1].buttons[4] = false;
    capture.begin(capture_input);
    capture_input.controllers[0].pov_directions[2] = 3;
    const auto captured_pov = capture.advance(capture_input);
    check(captured_pov.status == CaptureStatus::Captured && captured_pov.binding.kind == BindingKind::JoystickPov &&
        captured_pov.binding.index == 2 && captured_pov.binding.direction == 3, "capture hat and direction");

    std::cout << "Passed " << checked << " binding checks.\n";
}
