// Wire-format definitions and validators for USB and Bluetooth reports.
#pragma once

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Wire layout checked against Sony's hid-playstation driver and SDL's PS5 driver.
// Report IDs are included. Both triggers occupy 11 bytes; USB L2 starts at 22.
namespace ufrds {
enum class Transport { USB, Bluetooth };
using Trigger = std::array<uint8_t, 11>;

inline Trigger off()
{
    Trigger effect{};
    effect[0] = 0x05; // Release the trigger stop, including a previous effect.
    return effect;
}

inline Trigger positions(const std::array<uint8_t, 10>& strengths, uint8_t frequency = 0)
{
    Trigger effect = off();
    uint16_t zones = 0;
    uint32_t values = 0;
    for (unsigned i = 0; i < strengths.size(); ++i) {
        if (strengths[i] > 8) return off();
        if (!strengths[i]) continue;
        zones |= uint16_t(1u << i);
        values |= uint32_t(strengths[i] - 1) << (3 * i);
    }
    if (!zones) return effect;
    effect[0] = frequency ? 0x26 : 0x21;
    effect[1] = uint8_t(zones);
    effect[2] = uint8_t(zones >> 8);
    for (unsigned i = 0; i < 4; ++i) effect[3 + i] = uint8_t(values >> (8 * i));
    effect[9] = frequency;
    return effect;
}

inline Trigger feedback(unsigned start, unsigned strength)
{
    if (start > 9 || strength > 8) return off();
    std::array<uint8_t, 10> values{};
    for (unsigned i = start; i < values.size(); ++i) values[i] = uint8_t(strength);
    return positions(values);
}

inline Trigger weapon(unsigned start, unsigned end, unsigned strength)
{
    if (start < 2 || start > 7 || end <= start || end > 8 || !strength || strength > 8) return off();
    Trigger effect{};
    uint16_t zones = uint16_t((1u << start) | (1u << end));
    effect[0] = 0x25;
    effect[1] = uint8_t(zones);
    effect[2] = uint8_t(zones >> 8);
    effect[3] = uint8_t(strength - 1);
    return effect;
}

// Native 0x22 "slope feedback" encoding, checked against the PC client's
// libScePad.dll serializer: zones are the two endpoints and byte 3 packs the
// end strength in the high nibble and the start strength in the low bits.
inline Trigger slope(unsigned start, unsigned end, unsigned startStrength, unsigned endStrength)
{
    if (start > 9 || end > 9 || !startStrength || startStrength > 8 ||
        !endStrength || endStrength > 8) return off();
    Trigger effect{};
    uint16_t zones = uint16_t((1u << start) | (1u << end));
    effect[0] = 0x22;
    effect[1] = uint8_t(zones);
    effect[2] = uint8_t(zones >> 8);
    effect[3] = uint8_t((((endStrength - 1) & 7) << 3) | ((startStrength - 1) & 7));
    return effect;
}

inline Trigger vibration(unsigned start, unsigned amplitude, unsigned frequency)
{
    if (start > 9 || amplitude > 8 || !frequency || frequency > 255) return off();
    std::array<uint8_t, 10> values{};
    for (unsigned i = start; i < values.size(); ++i) values[i] = uint8_t(amplitude);
    return positions(values, uint8_t(frequency));
}

struct Output {
    uint8_t rightMotor = 0, leftMotor = 0;
    Trigger rightTrigger = off(), leftTrigger = off();
    // PC libScePad controls these fields through the common 47-byte output
    // section.  Validity flags are carried separately so a lightbar update
    // never clears a pending trigger/audio update.
    struct Lightbar {
        bool lightbar = false;
        uint8_t red = 0, green = 0, blue = 0;
        uint8_t brightness = 0;
        bool player = false;
        uint8_t playerLeds = 0;
        bool setup = false;
        uint8_t setupValue = 0;
        bool muteLed = false;
        bool muteLedOn = false;
        bool releaseLeds = false;
        bool operator==(const Lightbar& other) const {
            return lightbar == other.lightbar && red == other.red && green == other.green && blue == other.blue &&
                   brightness == other.brightness && player == other.player && playerLeds == other.playerLeds &&
                   setup == other.setup && setupValue == other.setupValue && muteLed == other.muteLed &&
                   muteLedOn == other.muteLedOn && releaseLeds == other.releaseLeds;
        }
        bool active() const { return lightbar || player || setup || muteLed || releaseLeds; }
    } lightbar;
    Output() = default;
    Output(uint8_t right, uint8_t left, const Trigger& rightEffect, const Trigger& leftEffect)
        : rightMotor(right), leftMotor(left), rightTrigger(rightEffect), leftTrigger(leftEffect) {}
    bool operator==(const Output& other) const {
        return rightMotor == other.rightMotor && leftMotor == other.leftMotor &&
               rightTrigger == other.rightTrigger && leftTrigger == other.leftTrigger && lightbar == other.lightbar;
    }
    bool active() const {
        return rightMotor || leftMotor || rightTrigger != off() || leftTrigger != off() || lightbar.active();
    }
};

inline constexpr uint8_t kValidFlag1MuteButtonLed = 1u << 0;
inline constexpr uint8_t kValidFlag1PowerSave = 1u << 1;
inline constexpr uint8_t kValidFlag1Lightbar = 1u << 2;
inline constexpr uint8_t kValidFlag1ReleaseLeds = 1u << 3;
inline constexpr uint8_t kValidFlag1PlayerLeds = 1u << 4;
inline constexpr uint8_t kValidFlag1AudioControl2 = 1u << 6;
inline constexpr uint8_t kValidFlag2LightbarSetup = 1u << 1;

// Exact 128-byte tables from the PC libScePad.dll DualSense serializer.
// See validation/20261018-dualsense-pcm/pc-speaker-volume.json for the source
// offsets and SHA-256 values. In particular, speaker index 14 is really 61.
inline constexpr std::array<uint8_t, 128> speakerVolumeLUT = {{
    0, 0, 0, 0, 61, 61, 61, 61, 61, 67, 67, 67, 67, 67, 61, 71,
    71, 71, 71, 75, 75, 75, 75, 75, 78, 78, 78, 78, 78, 80, 80, 80,
    80, 80, 82, 82, 82, 82, 82, 83, 83, 83, 83, 83, 84, 84, 84, 84,
    84, 85, 85, 85, 85, 85, 86, 86, 86, 86, 86, 87, 87, 87, 87, 87,
    88, 88, 88, 88, 88, 89, 89, 89, 89, 89, 90, 90, 90, 90, 90, 91,
    91, 91, 91, 91, 92, 92, 92, 92, 92, 93, 93, 93, 93, 93, 94, 94,
    94, 94, 94, 95, 95, 95, 95, 95, 96, 96, 96, 96, 96, 97, 97, 97,
    97, 97, 98, 98, 98, 98, 98, 99, 99, 99, 99, 99, 100, 100, 100, 100,
}};
inline constexpr std::array<uint8_t, 128> headphoneVolumeLUT = {{
    0, 0, 0, 0, 32, 32, 32, 32, 32, 37, 37, 37, 37, 37, 41, 41,
    41, 41, 41, 45, 45, 45, 45, 45, 49, 49, 49, 49, 49, 53, 53, 53,
    53, 53, 57, 57, 57, 57, 57, 61, 61, 61, 61, 61, 64, 64, 64, 64,
    64, 67, 67, 67, 67, 67, 70, 70, 70, 70, 70, 73, 73, 73, 73, 73,
    75, 75, 75, 75, 75, 77, 77, 77, 77, 77, 79, 79, 79, 79, 79, 81,
    81, 81, 81, 81, 83, 83, 83, 83, 83, 85, 85, 85, 85, 85, 87, 87,
    87, 87, 87, 89, 89, 89, 89, 89, 91, 91, 91, 91, 91, 93, 93, 93,
    93, 93, 95, 95, 95, 95, 95, 97, 97, 97, 97, 97, 99, 99, 99, 99,
}};
inline constexpr std::array<uint8_t, 128> microphoneVolumeLUT = {{
    0, 24, 25, 25, 25, 26, 26, 26, 27, 27, 27, 27, 28, 28, 28, 29,
    29, 29, 30, 30, 30, 31, 31, 31, 32, 32, 32, 33, 33, 33, 33, 34,
    34, 34, 35, 35, 35, 36, 36, 36, 37, 37, 37, 38, 38, 38, 38, 39,
    39, 39, 40, 40, 40, 41, 41, 41, 42, 42, 42, 43, 43, 43, 44, 44,
    44, 44, 45, 45, 45, 46, 46, 46, 47, 47, 47, 48, 48, 48, 49, 49,
    49, 50, 50, 50, 50, 51, 51, 51, 52, 52, 52, 53, 53, 53, 54, 54,
    54, 55, 55, 55, 55, 56, 56, 56, 57, 57, 57, 58, 58, 58, 59, 59,
    59, 60, 60, 60, 61, 61, 61, 61, 62, 62, 62, 63, 63, 63, 64, 64,
}};

// Cached hardware gains and pending validity bits, matching the native shared
// report semantics. 255 skips one field without clearing an earlier update.
// Reject all invalid arguments before changing any field or validity bit.
struct AudioControl {
    uint8_t validFlag0 = 0;
    uint8_t headphoneVolume = 0, speakerVolume = 0, microphoneVolume = 0;
    uint8_t audioControl = 0;

    static bool validVolume(uint8_t logical) { return logical <= 127 || logical == 255; }

    bool setVolumeGain(uint8_t speaker, uint8_t headphone, uint8_t microphone) {
        if (!validVolume(speaker) || !validVolume(headphone) || !validVolume(microphone)) return false;
        if (speaker != 255) {
            speakerVolume = speakerVolumeLUT[speaker];
            validFlag0 |= 0x20;
        }
        if (headphone != 255) {
            headphoneVolume = headphoneVolumeLUT[headphone];
            validFlag0 |= 0x10;
        }
        if (microphone != 255) {
            microphoneVolume = microphoneVolumeLUT[microphone];
            validFlag0 |= 0x40;
        }
        return true;
    }

    // The game's native wrapper supplies the same logical speaker/headphone
    // byte and a separate zero microphone byte, including for a 255 request.
    bool setControllerSpeakerVolume(uint8_t logical) { return setVolumeGain(logical, logical, 0); }

    bool setOutputPath(uint8_t path) {
        if (path > 3) return false;
        audioControl = uint8_t((audioControl & 0xcf) | (path << 4));
        validFlag0 |= 0x80;
        return true;
    }

    bool operator==(const AudioControl& other) const {
        return validFlag0 == other.validFlag0 && headphoneVolume == other.headphoneVolume &&
               speakerVolume == other.speakerVolume && microphoneVolume == other.microphoneVolume &&
               audioControl == other.audioControl;
    }
};

inline AudioControl speakerAudioControl(uint8_t logical = 127)
{
    AudioControl result;
    result.setControllerSpeakerVolume(logical);
    result.setOutputPath(3);
    return result;
}

inline uint32_t crcStep(uint32_t crc, uint8_t byte)
{
    crc ^= byte;
    for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    return crc;
}
inline uint32_t crc(uint8_t seed, const uint8_t* bytes, size_t length)
{
    uint32_t result = crcStep(0xffffffffu, seed);
    for (size_t i = 0; i < length; ++i) result = crcStep(result, bytes[i]);
    return ~result;
}
inline uint32_t read32(const uint8_t* bytes)
{
    return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
           (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

struct Report {
    std::array<uint8_t, 78> bytes{};
    size_t length = 0;
};
inline Report beginReport(Transport transport, uint8_t sequence)
{
    Report result;
    result.bytes[0] = transport == Transport::USB ? 0x02 : 0x31;
    result.length = transport == Transport::USB ? 48 : 78;
    if (transport == Transport::Bluetooth) {
        result.bytes[1] = uint8_t((sequence & 0x0f) << 4);
        result.bytes[2] = 0x10;
    }
    return result;
}

inline void applyAudioControl(Report& result, Transport transport, const AudioControl& audio)
{
    const size_t common = transport == Transport::USB ? 1 : 3;
    result.bytes[common] |= audio.validFlag0 & 0xf0;
    result.bytes[common + 4] = audio.headphoneVolume;
    result.bytes[common + 5] = audio.speakerVolume;
    result.bytes[common + 6] = audio.microphoneVolume;
    result.bytes[common + 7] = audio.audioControl;
    if (transport == Transport::USB && (audio.validFlag0 & 0xf0)) {
        // libScePad validates AudioControl2 for 054c:0ce6 after the
        // volume/path helpers. The default device state 08 0b encodes zero.
        result.bytes[common + 1] |= kValidFlag1AudioControl2;
        result.bytes[common + 36] = 0;
    }
}

inline void applyLightbar(Report& result, Transport transport, const Output::Lightbar& leds)
{
    const size_t common = transport == Transport::USB ? 1 : 3;
    // Common output layout (47 bytes) follows the Linux hid-playstation
    // driver and the PC libScePad serializer: flags, audio, reserved bytes,
    // then LED/lightbar controls at common+38..46.
    if (leds.muteLed) {
        result.bytes[common + 1] |= kValidFlag1MuteButtonLed;
        result.bytes[common + 8] = leds.muteLedOn ? 1 : 0;
    }
    if (leds.releaseLeds) result.bytes[common + 1] |= kValidFlag1ReleaseLeds;
    if (leds.lightbar) {
        result.bytes[common + 1] |= kValidFlag1Lightbar;
        result.bytes[common + 42] = leds.brightness;
        result.bytes[common + 44] = leds.red;
        result.bytes[common + 45] = leds.green;
        result.bytes[common + 46] = leds.blue;
    }
    if (leds.player) {
        result.bytes[common + 1] |= kValidFlag1PlayerLeds;
        result.bytes[common + 43] = leds.playerLeds & 0x1f;
    }
    if (leds.setup) {
        result.bytes[common + 38] |= kValidFlag2LightbarSetup;
        result.bytes[common + 41] = leds.setupValue;
    }
}

inline void finishReport(Report& result, Transport transport)
{
    if (transport == Transport::Bluetooth) {
        uint32_t checksum = crc(0xa2, result.bytes.data(), 74);
        for (unsigned i = 0; i < 4; ++i) result.bytes[74 + i] = uint8_t(checksum >> (8 * i));
    }
}

inline Report report(Transport transport, const Output& output, uint8_t sequence,
                     bool updateMotors, const AudioControl& audio)
{
    Report result = beginReport(transport, sequence);
    const size_t common = transport == Transport::USB ? 1 : 3;
    // Bit 1 selects classic rumble and DISABLES audio haptics (SDL PS5
    // UpdateEffects). Clear both rumble bits to restore USB PCM haptics.
    // Trigger validity bits 2/3 remain independent of that mode selection.
    result.bytes[common] = updateMotors ? 0x0f : 0x0c;
    applyAudioControl(result, transport, audio);
    applyLightbar(result, transport, output.lightbar);
    result.bytes[common + 2] = output.rightMotor;
    result.bytes[common + 3] = output.leftMotor;
    memcpy(result.bytes.data() + common + 10, output.rightTrigger.data(), 11);
    memcpy(result.bytes.data() + common + 21, output.leftTrigger.data(), 11);
    finishReport(result, transport);
    return result;
}

inline Report report(Transport transport, const Output& output, uint8_t sequence,
                     bool updateMotors = true, bool speaker = false)
{
    return report(transport, output, sequence, updateMotors,
                  speaker ? speakerAudioControl() : AudioControl{});
}

// Audio-only output report. Keep the trigger/motor enable bits clear so this
// refresh cannot disturb an active adaptive-trigger effect or a game rumble.
// Leave HAPTICS_SELECT clear so the volume/path update preserves audio
// haptics. AUDIO_CONTROL_ENABLE and speaker volume lift the speaker mute.
inline Report speaker(Transport transport, uint8_t sequence, const AudioControl& audio)
{
    Report result = beginReport(transport, sequence);
    applyAudioControl(result, transport, audio);
    finishReport(result, transport);
    return result;
}

inline Report speaker(Transport transport, uint8_t sequence)
{
    return speaker(transport, sequence, speakerAudioControl());
}

// The USB audio endpoint accepts PCM while the controller's internal power
// control still mutes its actuators/speaker. This is the measured 48-byte
// hardware enable packet; no trigger, motor, volume or preamp fields are valid.
// HAPTICS_SELECT must stay clear or the controller switches to classic rumble.
inline Report audioPcmEnable()
{
    Report result = beginReport(Transport::USB, 0);
    result.bytes[2] = kValidFlag1PowerSave; // Validates the zero power-save byte at offset 10.
    return result;
}

struct TouchPoint {
    // Keep the wire's full twelve-bit coordinate values. Inactive contacts
    // retain their seven-bit ID; their coordinates must not drive interaction.
    uint16_t x = 0, y = 0;
    uint8_t id = 0;
    bool active = false;
    bool operator==(const TouchPoint& other) const {
        return x == other.x && y == other.y && id == other.id && active == other.active;
    }
};
struct Touchpad {
    // Simple Bluetooth reports expose the click but omit touch coordinates.
    // A false available flag cannot be interpreted as a stationary contact.
    bool available = false, pressed = false;
    std::array<TouchPoint, 2> points{};
    bool operator==(const Touchpad& other) const {
        return available == other.available && pressed == other.pressed && points == other.points;
    }
};
struct Vec3i16 {
    int16_t x = 0, y = 0, z = 0;
    bool operator==(const Vec3i16& other) const { return x == other.x && y == other.y && z == other.z; }
};
struct BatteryState {
    bool known = false, charging = false, full = false;
    uint8_t raw = 0, level = 0;
    bool operator==(const BatteryState& other) const {
        return known == other.known && charging == other.charging && full == other.full &&
               raw == other.raw && level == other.level;
    }
};
struct Input {
    uint8_t leftTrigger = 0, rightTrigger = 0;
    uint32_t buttons = 0;
    bool jackKnown = false, jackConnected = false;
    bool micKnown = false, micMuted = false;
    bool motionKnown = false;
    Vec3i16 gyro{}, accel{};
    uint32_t sensorTimestamp = 0;
    BatteryState battery{};
    Touchpad touchpad{};
};
inline bool input(Transport transport, uint32_t reportID, const uint8_t* bytes, size_t length, Input& result)
{
    if (!bytes) return false;
    // IOHID implementations may supply the ID separately. Normalize by the known
    // report length, never by a joystick byte that happens to equal the ID.
    std::array<uint8_t, 78> normalized{};
    size_t expected = reportID == 0x31 ? 78 : transport == Transport::USB ? 64 : 10;
    if (length == expected - 1) {
        normalized[0] = uint8_t(reportID);
        memcpy(normalized.data() + 1, bytes, length);
        bytes = normalized.data();
        length = expected;
    }
    if (length != expected || bytes[0] != reportID) return false;
    Input parsed;
    if (transport == Transport::Bluetooth && reportID == 0x01) {
        parsed.leftTrigger = bytes[8];
        parsed.rightTrigger = bytes[9];
        parsed.buttons = (uint32_t(bytes[5]) & 0xf0) | (uint32_t(bytes[6]) << 8) | (uint32_t(bytes[7] & 7) << 16);
    } else {
        if ((transport == Transport::USB && reportID != 0x01) ||
            (transport == Transport::Bluetooth && reportID != 0x31)) return false;
        if (reportID == 0x31 && crc(0xa1, bytes, 74) != read32(bytes + 74)) return false;
        size_t common = reportID == 0x31 ? 2 : 1;
        parsed.leftTrigger = bytes[common + 4];
        parsed.rightTrigger = bytes[common + 5];
        parsed.buttons = (uint32_t(bytes[common + 7]) & 0xf0) |
                         (uint32_t(bytes[common + 8]) << 8) | (uint32_t(bytes[common + 9]) << 16);
        // SDL PS5StatePacket ucConnectState is common byte 53; its bit 0
        // matches Linux DS_STATUS1_HP_DETECT. Simple BT lacks this state.
        parsed.jackKnown = true;
        parsed.jackConnected = (bytes[common + 53] & 1) != 0;
        // Sony hid-playstation / SDL PS5StatePacket: two four-byte contacts at
        // common offsets 32 and 36. USB/BT put common at absolute byte 1/2.
        parsed.touchpad.available = true;
        parsed.motionKnown = true;
        auto read16 = [](const uint8_t* value) -> int16_t {
            return int16_t(uint16_t(value[0]) | (uint16_t(value[1]) << 8));
        };
        parsed.gyro = {read16(bytes + common + 14), read16(bytes + common + 16), read16(bytes + common + 18)};
        parsed.accel = {read16(bytes + common + 20), read16(bytes + common + 22), read16(bytes + common + 24)};
        parsed.sensorTimestamp = read32(bytes + common + 26);
        // status[0] is the battery capacity/charging nibble, status[1]
        // carries headset and microphone state.  The game's PC wrapper
        // exposes the same values through GetJackState/ReadState.
        parsed.battery.known = true;
        parsed.battery.raw = bytes[common + 52];
        uint8_t capacity = parsed.battery.raw & 0x0f;
        parsed.battery.full = capacity == 0x0b;
        parsed.battery.level = parsed.battery.full ? 100 : uint8_t(std::min<unsigned>(100, unsigned(capacity) * 10));
        parsed.battery.charging = (parsed.battery.raw & 0xf0) != 0;
        parsed.micKnown = true;
        parsed.micMuted = ((bytes[common + 53] & 0x04) != 0) || ((parsed.buttons & (1u << 18)) != 0);
        for (size_t i = 0; i < parsed.touchpad.points.size(); ++i) {
            const uint8_t* contact = bytes + common + 32 + 4 * i;
            auto& point = parsed.touchpad.points[i];
            point.id = contact[0] & 0x7f;
            point.active = (contact[0] & 0x80) == 0;
            point.x = uint16_t(contact[1]) | (uint16_t(contact[2] & 0x0f) << 8);
            point.y = uint16_t(contact[2] >> 4) | (uint16_t(contact[3]) << 4);
        }
    }
    parsed.touchpad.pressed = (parsed.buttons & 0x20000u) != 0;
    result = parsed;
    return true;
}
} // namespace ufrds
