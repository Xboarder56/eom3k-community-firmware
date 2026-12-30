# The documents

Which document is for whom. New here? Start with the [README](../README.md).

## For users

| Document | Read it for |
|---|---|
| [UserGuide.md](UserGuide.md) | How to use what this firmware adds: STOP and the controls lock, Wi-Fi, updates, the edging settings, orgasm detection, recording, Bluetooth accessories, Bluetooth Remote and plugins. Start here. |
| [WebUI.md](WebUI.md) | The control page in a browser: its pages, its STOP and what it cannot do, plugins and firmware updates from the page, Bluetooth Remote. |
| [Configuration.md](Configuration.md) | Every setting, with its default, its range and what to know before you change it. |
| [Replay.md](Replay.md) | Try other settings on a recording, in a browser or on the command line. |
| [Differences.md](Differences.md) | What differs from Maus-Tec's firmware, and what acts differently. |
| [CHANGELOG.md](../CHANGELOG.md), [changes/2.1.3.md](changes/2.1.3.md) | What each version changed, how to update and how to go back. |
| [Edge-o-Matic_UserGuide.pdf](Edge-o-Matic_UserGuide.pdf) | Maus-Tec's own guide to the device. It describes the stock firmware and is not changed here. |

Where the safety statements are: [the stop button and the controls lock](UserGuide.md#the-stop-button-and-the-controls-lock),
[what stops when a phone is lost](UserGuide.md#bluetooth-remote-experimental),
[accessories and a lost cable](UserGuide.md#bluetooth-accessories), and
[the page's STOP](WebUI.md#stop). The control page and the WebSocket have no password.

A problem? [How to report it](UserGuide.md#reporting-a-problem).

## For developers

| Document | Read it for |
|---|---|
| [AGENTS.md](../AGENTS.md), [AUDIT.md](../AUDIT.md) | The rules for changing code, the commands, and how to review. Read these first. |
| [Building.md](Building.md) | Building the firmware, the update channels and test builds, the project's web pages. |
| [IDF61.md](IDF61.md) | The ESP-IDF 6.1 build: what it is made of, tasks and cores, updates and the flash, switching between the two builds. |
| [WebSocket.md](WebSocket.md) | The WebSocket API for apps and scripts: every command, reading and event. |
| [BLE.md](BLE.md) | The protocol of Bluetooth Remote (called Phone Link there). |
| [PluginHostAPI.md](PluginHostAPI.md) | The functions and events this firmware adds for plugins. |
| [Serial.md](Serial.md) | The USB serial port, and why it takes no commands. |
| [ReleaseTemplate.md](ReleaseTemplate.md) | How the release notes are written. |
| The tools' own pages | [replay](../tools/replay/README.md), [ui-render](../tools/ui-render/README.md) (every menu as a picture), [ws-stress](../tools/ws-stress/README.md) (tests of the WebSocket), [wifi-setup](../tools/wifi-setup/README.md), [ble-phone](../tools/ble-phone/README.md), [plugin-tests](../tools/plugin-tests/README.md). |
