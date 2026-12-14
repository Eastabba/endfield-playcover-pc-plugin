#include "../UFRDualSenseProtocol.hpp"
#include "dualsense_audio_protocol_golden.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

template <size_t N>
static void checkReport(const ufrds::Report& actual, const uint8_t (&expected)[N], const char* message)
{
    check(actual.length == N && !std::memcmp(actual.bytes.data(), expected, N), message);
    for (size_t i = N; i < actual.bytes.size(); ++i)
        check(actual.bytes[i] == 0, "unused report bytes stay zero");
}

static void volumeTests()
{
    check(!std::memcmp(ufrds::speakerVolumeLUT.data(), golden::speaker, 128), "all 128 native speaker table bytes");
    check(!std::memcmp(ufrds::headphoneVolumeLUT.data(), golden::headphone, 128), "all 128 native headphone table bytes");
    check(!std::memcmp(ufrds::microphoneVolumeLUT.data(), golden::microphone, 128), "all 128 native microphone table bytes");
    for (unsigned i = 0; i <= 127; ++i) {
        ufrds::AudioControl audio;
        check(audio.setVolumeGain(uint8_t(i), uint8_t(i), uint8_t(i)), "all native logical gains accepted");
        check(audio.validFlag0 == 0x70 && audio.speakerVolume == golden::speaker[i] &&
              audio.headphoneVolume == golden::headphone[i] && audio.microphoneVolume == golden::microphone[i],
              "every logical gain uses its exact native lookup table");
    }
    auto audio = ufrds::speakerAudioControl();
    check(audio.validFlag0 == 0xf0 && audio.speakerVolume == 100 &&
          audio.headphoneVolume == 99 && audio.microphoneVolume == 0 && audio.audioControl == 0x30,
          "native game logical127 default applies all gains and the output path");
    const auto before = audio;
    check(audio.setVolumeGain(255, 255, 255) && audio == before, "all sentinel fields retain gains and queued validity bits");
    for (unsigned i = 128; i <= 254; ++i) {
        check(!audio.setVolumeGain(uint8_t(i), 0, 0) && audio == before, "invalid speaker leaves all state unchanged");
        check(!audio.setVolumeGain(0, uint8_t(i), 0) && audio == before, "invalid headphone leaves all state unchanged");
        check(!audio.setVolumeGain(0, 0, uint8_t(i)) && audio == before, "invalid microphone leaves all state unchanged");
        check(!audio.setControllerSpeakerVolume(uint8_t(i)) && audio == before, "invalid game gain leaves all state unchanged");
    }
    ufrds::AudioControl partial;
    check(partial.setVolumeGain(14, 255, 255) && partial.validFlag0 == 0x20 && partial.speakerVolume == 61,
          "sentinels do not introduce absent headphone/microphone validity bits");
    check(partial.setVolumeGain(255, 9, 255) && partial.validFlag0 == 0x30 && partial.speakerVolume == 61 && partial.headphoneVolume == 37,
          "later queued update preserves an earlier speaker update");
    check(partial.setVolumeGain(255, 255, 127) && partial.validFlag0 == 0x70 && partial.microphoneVolume == 64,
          "microphone uses native table with a distinct full scale");
    check(partial.setControllerSpeakerVolume(255) && partial.speakerVolume == 61 && partial.headphoneVolume == 37 &&
          partial.microphoneVolume == 0 && partial.validFlag0 == 0x70,
          "game wrapper sentinel skips speaker/headphone and separately supplies mic0");
    for (unsigned old = 0; old <= 255; ++old) {
        for (unsigned path = 0; path <= 3; ++path) {
            ufrds::AudioControl routed;
            routed.audioControl = uint8_t(old);
            check(routed.setOutputPath(uint8_t(path)) && routed.audioControl == ((old & 0xcf) | (path << 4)) &&
                  routed.validFlag0 == 0x80, "native output path merge preserves every unrelated control bit");
        }
    }
    for (unsigned path = 4; path <= 255; ++path)
        check(!audio.setOutputPath(uint8_t(path)) && audio == before, "invalid output path is atomic");
}

static void reportTests()
{
    checkReport(ufrds::speaker(ufrds::Transport::USB, 0), golden::usbSpeaker, "complete default USB audio-only report");
    checkReport(ufrds::speaker(ufrds::Transport::Bluetooth, 15), golden::bluetoothSpeaker, "complete default Bluetooth audio-only report and independent CRC");
    ufrds::Output output;
    output.rightMotor = 44;
    output.leftMotor = 88;
    output.rightTrigger = {{0x25, 0x44, 0, 2, 0, 0, 0, 0, 0, 0, 0}};
    output.leftTrigger = {{0x21, 0xfe, 3, 0x48, 0x92, 0x24, 9, 0, 0, 0, 0}};
    checkReport(ufrds::report(ufrds::Transport::USB, output, 0, true, true), golden::usbCombined,
                "source-compatible USB motor/trigger/audio report has exact native gains");
    const auto defaults = ufrds::speakerAudioControl();
    checkReport(ufrds::report(ufrds::Transport::USB, output, 0, true, defaults), golden::usbCombined,
                "AudioControl overload matches source-compatible USB default");
    checkReport(ufrds::report(ufrds::Transport::Bluetooth, output, 15, false, defaults), golden::bluetoothCombined,
                "Bluetooth AudioControl overload retains trigger effects without selecting rumble");
    ufrds::AudioControl custom;
    custom.audioControl = 0xa5;
    check(custom.setOutputPath(0) && custom.setVolumeGain(14, 9, 127), "prepare native custom audio state");
    checkReport(ufrds::speaker(ufrds::Transport::USB, 0, custom), golden::usbCustomAudio,
                "custom state writes all volume fields and preserves nonpath control bits");
    ufrds::AudioControl partial;
    partial.setVolumeGain(14, 255, 255);
    checkReport(ufrds::speaker(ufrds::Transport::Bluetooth, 7, partial), golden::bluetoothPartial,
                "Bluetooth partial update omits unrelated validity bits and has independent CRC");
    const auto noAudio = ufrds::report(ufrds::Transport::USB, output, 0);
    check(noAudio.bytes[1] == 0x0f && !noAudio.bytes[5] && !noAudio.bytes[6] && !noAudio.bytes[7] && !noAudio.bytes[8],
          "source-compatible no-audio report keeps original motor and trigger flag behavior");
    for (auto transport : {ufrds::Transport::USB, ufrds::Transport::Bluetooth}) {
        const auto onlyAudio = ufrds::speaker(transport, 0);
        const auto combined = ufrds::report(transport, output, 0, false, true);
        const size_t common = transport == ufrds::Transport::USB ? 1 : 3;
        check(!(onlyAudio.bytes[common] & 0x0f) && !(combined.bytes[common] & 3),
              "audio report and PCM-compatible combined report preserve audio haptics");
        check(!onlyAudio.bytes[common + 1] && !onlyAudio.bytes[common + 37] &&
              !combined.bytes[common + 1] && !combined.bytes[common + 37],
              "neither report path writes AudioControl2 validity or a guessed preamp value");
    }
}

static void inputTests()
{
    ufrds::Input parsed;
    check(ufrds::input(ufrds::Transport::USB, 1, golden::usbJackConnected, sizeof(golden::usbJackConnected), parsed) &&
          parsed.jackKnown && parsed.jackConnected && parsed.leftTrigger == 64 && parsed.rightTrigger == 192,
          "USB native jack bit at absolute byte54");
    check(ufrds::input(ufrds::Transport::USB, 1, golden::usbJackConnected + 1, sizeof(golden::usbJackConnected) - 1, parsed) &&
          parsed.jackKnown && parsed.jackConnected, "USB separately supplied report ID retains correct jack offset");
    check(ufrds::input(ufrds::Transport::USB, 1, golden::usbJackDisconnected, sizeof(golden::usbJackDisconnected), parsed) &&
          parsed.jackKnown && !parsed.jackConnected, "USB unrelated connection bits and adjacent bytes do not imply a headphone");
    check(ufrds::input(ufrds::Transport::Bluetooth, 0x31, golden::bluetoothJackConnected, sizeof(golden::bluetoothJackConnected), parsed) &&
          parsed.jackKnown && parsed.jackConnected, "enhanced Bluetooth native jack bit at absolute byte55 and independent CRC");
    check(ufrds::input(ufrds::Transport::Bluetooth, 0x31, golden::bluetoothJackDisconnected, sizeof(golden::bluetoothJackDisconnected), parsed) &&
          parsed.jackKnown && !parsed.jackConnected, "enhanced Bluetooth unplugged state and independent CRC");
    const auto before = parsed;
    uint8_t corrupt[sizeof(golden::bluetoothJackConnected)];
    std::memcpy(corrupt, golden::bluetoothJackConnected, sizeof(corrupt));
    corrupt[55] ^= 1;
    check(!ufrds::input(ufrds::Transport::Bluetooth, 0x31, corrupt, sizeof(corrupt), parsed) &&
          parsed.jackKnown == before.jackKnown && parsed.jackConnected == before.jackConnected,
          "invalid Bluetooth CRC cannot change cached jack state");
    const uint8_t simple[10] = {1, 128, 128, 128, 128, 0x28, 3, 0, 64, 192};
    check(ufrds::input(ufrds::Transport::Bluetooth, 1, simple, sizeof(simple), parsed) && !parsed.jackKnown && !parsed.jackConnected,
          "simple Bluetooth input carries no known jack state");
}

static void sensorAndLedTests()
{
    uint8_t usb[64]{};
    usb[0] = 0x01;
    // USB report common starts at byte 1.  Populate signed gyro/accel and
    // timestamp at the native DualSense offsets.
    auto put16 = [&](size_t offset, int16_t value) {
        uint16_t raw = uint16_t(value);
        usb[offset] = uint8_t(raw); usb[offset + 1] = uint8_t(raw >> 8);
    };
    put16(15, -123); put16(17, 456); put16(19, 789);
    put16(21, -1000); put16(23, 2000); put16(25, -3000);
    usb[27] = 0x78; usb[28] = 0x56; usb[29] = 0x34; usb[30] = 0x12;
    usb[53] = 0x12; // capacity=2, charging nibble=1
    usb[54] = 0x05; // headset + mic mute status bits
    ufrds::Input parsed;
    check(ufrds::input(ufrds::Transport::USB, 1, usb, sizeof(usb), parsed), "USB sensor packet parses");
    check(parsed.motionKnown && parsed.gyro == ufrds::Vec3i16{-123,456,789} &&
          parsed.accel == ufrds::Vec3i16{-1000,2000,-3000} && parsed.sensorTimestamp == 0x12345678,
          "USB gyro/accelerometer/timestamp use native little-endian offsets");
    check(parsed.battery.known && parsed.battery.level == 20 && parsed.battery.charging &&
          !parsed.battery.full && parsed.micKnown && parsed.micMuted && parsed.jackConnected,
          "USB battery/charging/mic/headset status is exposed without guessing");

    ufrds::Output leds;
    leds.lightbar.lightbar = true; leds.lightbar.red = 0x11; leds.lightbar.green = 0x22; leds.lightbar.blue = 0x33;
    leds.lightbar.brightness = 2; leds.lightbar.player = true; leds.lightbar.playerLeds = 0x15;
    leds.lightbar.muteLed = true; leds.lightbar.muteLedOn = true; leds.lightbar.setup = true; leds.lightbar.setupValue = 2;
    auto report = ufrds::report(ufrds::Transport::USB, leds, 0, false, ufrds::AudioControl{});
    check((report.bytes[2] & (ufrds::kValidFlag1MuteButtonLed | ufrds::kValidFlag1Lightbar | ufrds::kValidFlag1PlayerLeds)) ==
              (ufrds::kValidFlag1MuteButtonLed | ufrds::kValidFlag1Lightbar | ufrds::kValidFlag1PlayerLeds),
          "USB LED validity bits are independent and complete");
    check((report.bytes[39] & ufrds::kValidFlag2LightbarSetup) && report.bytes[42] == 2 && report.bytes[43] == 2 &&
          report.bytes[44] == 0x15 && report.bytes[45] == 0x11 && report.bytes[46] == 0x22 && report.bytes[47] == 0x33 && report.bytes[9] == 1,
          "USB lightbar/player/mute fields use the PC report offsets");

    auto bluetooth = ufrds::report(ufrds::Transport::Bluetooth, leds, 7, false, ufrds::AudioControl{});
    check(bluetooth.length == 78 && bluetooth.bytes[0] == 0x31 && bluetooth.bytes[1] == 0x70 && bluetooth.bytes[2] == 0x10,
          "Bluetooth LED report retains sequence/tag header");
    check(ufrds::crc(0xa2, bluetooth.bytes.data(), 74) == ufrds::read32(bluetooth.bytes.data() + 74),
          "Bluetooth LED report keeps independent output CRC");
}

int main()
{
    volumeTests();
    reportTests();
    inputTests();
    sensorAndLedTests();
    std::puts("DualSense native audio protocol tests passed (LUT, haptics, CRC, IMU, battery, LEDs, jack/mic status)");
}
