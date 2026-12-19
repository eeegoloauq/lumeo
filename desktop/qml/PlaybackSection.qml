import QtQuick
import Lumeo

SettingsBlock {
    id: block

    required property var settings

    title: qsTrId("settingsPlayback")
    section: "playback"

    readonly property var current: Preferences.current
    readonly property bool known: current.seekStep !== undefined

    function set(key, value) {
        settings.set(section, key, value)
    }

    function afterSeconds(value) {
        const text = Number(value).toLocaleString(Qt.locale(), "f", 1).replace(/[.,]0$/, "")
        return qsTrId("settingsAfterSeconds").arg(text)
    }

    SettingsCard {
        SettingRow {
            visible: block.known
            label: qsTrId("settingsCopyToPlay")

            Segments {
                objectName: "askCopy"
                choices: [
                    { value: false, label: qsTrId("itemReleaseAutomatic") },
                    { value: true, label: qsTrId("settingsAskEveryTime") },
                ]
                selected: block.current.askCopy
                onPicked: value => block.set("askCopy", value)
            }
        }
        // It orders, it does not filter: a sharper copy that is better
        // seeded still plays (decisions/sources.md).
        SettingRow {
            visible: block.current.maxQuality !== undefined
            label: qsTrId("settingsHighestQuality")

            Segments {
                objectName: "maxQuality"
                choices: [
                    { value: "screen", label: qsTrId("settingsQualityScreen") },
                    { value: "1080p", label: "1080p" },
                    { value: "2160p", label: "4K" },
                    { value: "any", label: qsTrId("settingsQualityAny") },
                ]
                selected: block.current.maxQuality
                onPicked: value => block.set("maxQuality", value)
            }
        }
        SettingRow {
            visible: block.known
            label: qsTrId("settingsShowNextEpisode")

            PreferenceStepper {
                objectName: "nextNotice"
                stored: block.current.nextNotice ?? 0
                min: 0
                max: 120
                step: 5
                describe: seconds => qsTrId("commonSeconds", seconds)
                lessTip: qsTrId("settingsEarlier")
                moreTip: qsTrId("settingsLater")
                onChosen: value => block.set("nextNotice", value)
            }
            Hint { text: qsTrId("settingsBeforeEnd") }
        }
        SettingRow {
            visible: block.known
            label: qsTrId("settingsPlayNextEpisode")

            PresetChoice {
                objectName: "nextCountdown"
                presets: [
                    { value: 0, label: qsTrId("settingsOnPress") },
                    { value: 2.5, label: qsTrId("settingsAfterTwoHalfSeconds") },
                    { value: 5, label: qsTrId("settingsAfterFiveSeconds") },
                ]
                value: block.current.nextCountdown ?? 0
                describe: seconds => block.afterSeconds(seconds)
                question: qsTrId("settingsPlayNextEpisodeAfter")
                unit: qsTrId("commonSecondUnit")
                decimals: 1
                min: 0.5
                max: 60
                initial: value === 0 ? 10 : value
                onChosen: value => block.set("nextCountdown", value)
            }
        }
        SettingRow {
            visible: block.known
            label: qsTrId("settingsArrowSkip")

            PresetChoice {
                objectName: "seekStep"
                presets: [
                    { value: 5, label: qsTrId("settingsFiveSeconds") },
                    { value: 10, label: qsTrId("settingsTenSeconds") },
                ]
                value: block.current.seekStep ?? 5
                describe: seconds => qsTrId("commonSeconds", seconds)
                question: qsTrId("settingsArrowSkipQuestion")
                unit: qsTrId("commonSecondUnit")
                min: 1
                max: 60
                initial: value
                onChosen: value => block.set("seekStep", value)
            }
            Hint { text: qsTrId("settingsShiftSkip") }
        }
        // Wayland never says a window is minimised, so there it does nothing.
        SettingRow {
            visible: !Qt.platform.pluginName.startsWith("wayland")
            label: qsTrId("settingsPauseMinimised")

            SettingSwitch {
                objectName: "pauseMinimised"
                label: qsTrId("settingsPauseMinimised")
                checked: LocalSettings.pauseMinimised
                onToggled: LocalSettings.pauseMinimised = checked
            }
        }
        // This machine's: its graphics.
        SettingRow {
            label: qsTrId("settingsHardwareDecoding")

            SettingSwitch {
                objectName: "hardwareDecoding"
                label: qsTrId("settingsHardwareDecoding")
                checked: LocalSettings.hardwareDecoding
                onToggled: LocalSettings.hardwareDecoding = checked
            }
        }
        // This machine's: whether it can afford a second decoder.
        SettingRow {
            label: qsTrId("settingsTimelinePreviews")
            hint: qsTrId("settingsTimelinePreviewsHint")

            SettingSwitch {
                objectName: "timelinePreviews"
                label: qsTrId("settingsTimelinePreviews")
                checked: LocalSettings.timelinePreviews
                onToggled: LocalSettings.timelinePreviews = checked
            }
        }
        // Without yt-dlp no trailer plays, so there is nothing to choose.
        SettingRow {
            visible: MpvFacts.ytdl
            label: qsTrId("settingsTrailerPreviews")
            hint: qsTrId("settingsTrailerPreviewsHint")

            SettingSwitch {
                objectName: "trailerPreviews"
                label: qsTrId("settingsTrailerPreviews")
                checked: LocalSettings.trailerPreviews
                onToggled: LocalSettings.trailerPreviews = checked
            }
        }
        SettingsWait { error: block.settings.errorIn(block.section) }
        ErrorRow { message: block.settings.errorIn(block.section) }
    }

    component Hint: Text {
        color: Tokens.muted
        font.family: Tokens.fontSans
        font.pixelSize: 12
    }
}
