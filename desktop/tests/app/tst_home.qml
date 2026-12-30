import QtQuick
import QtTest
import Lumeo

Item {
    id: window
    width: 1440
    height: 900

    Component { id: navigationComponent; Navigation {} }
    Component { id: shellComponent; Shell { anchors.fill: parent; focus: true } }

    TestCase {
        name: "Home"
        when: windowShown

        property var shell
        property var navigation

        // A shelf long enough to scroll sideways.
        function films(count) {
            const items = []
            for (let i = 0; i < count; ++i)
                items.push({ id: "tt" + (1000 + i), kind: "movie", title: "Film " + i, year: 1950 + i })
            return { items: items }
        }

        function cleanup() {
            fakeCore.answer("GET", "/api/v1/continue", 200, [])
            shell.destroy()
        }

        function init() {
            fakeCore.answer("GET", "/api/v1/catalog", 200, films(30))
            navigation = createTemporaryObject(navigationComponent, window)
            // Made and destroyed here, so it goes before what it is made from.
            shell = shellComponent.createObject(window, { navigation: navigation })
            tryVerify(() => findChild(shell, "play") !== null, 5000, "the hero")
            // The shelves kept made, to a screen past the window, are made
            // over the next frames, and until they are the list's height is a
            // guess that a wheel can land in the middle of.
            const list = findChild(shell, "shelves")
            tryVerify(() => {
                let last = 0
                while (list.itemAtIndex(last + 1))
                    ++last
                const item = list.itemAtIndex(last)
                return last === list.count - 1 || item.y + item.height >= list.contentY + list.height + list.cacheBuffer
            }, 5000, "the shelves within reach")
            // Laid out, so the pointer lands where the items are drawn.
            waitForPolish(window.Window.window)
        }

        // A row that took the wheel stopped the page wherever the pointer
        // rested; sideways is shift with the wheel (decisions/interface.md).
        function test_theWheelOverAShelfScrollsThePageAndShiftScrollsTheShelf() {
            const list = findChild(shell, "shelves")
            const strip = findChild(findChild(shell, "shelf-movie/top/"), "strip")
            const start = strip.contentX
            mouseWheel(strip, 400, 100, 0, -120)
            tryVerify(() => list.contentY > 0, 2000, "the page moved")
            compare(strip.contentX, start)

            mouseWheel(strip, 400, 100, 0, -120, Qt.NoButton, Qt.ShiftModifier)
            tryVerify(() => strip.contentX > start, 2000, "the shelf moved")
        }

        // An arrow inside the row's list took the row's hover from it, so it
        // hid as soon as it was pointed at and came back, over and over.
        function test_anArrowUnderThePointerStays() {
            const strip = findChild(findChild(shell, "shelf-movie/top/"), "strip")
            const arrow = findChild(strip, "on")
            mouseMove(strip, strip.width - 20, strip.height / 2)
            tryCompare(arrow, "opacity", 1, 2000)
            // Two turns of the flicker, which took about 300 ms.
            wait(600)
            compare(arrow.opacity, 1)
        }

        // Flickable's wheel dropped the rest of a notch when the next came, so
        // spinning faster scrolled less. Quick notches now add up, each one
        // step: a gain that multiplied them made spins fly past.
        function test_notchesThatComeQuicklyAddUpAStepEach() {
            const list = findChild(shell, "shelves")
            const wheel = findChild(shell, "wheel")
            wheel.duration = 1000
            const start = list.contentY
            for (let i = 0; i < 3; ++i)
                mouseWheel(list, 700, 300, 0, -120)
            compare(wheel.goal, start + 3 * wheel.step)
            wheel.glide.complete()
            compare(list.contentY, start + 3 * wheel.step)
        }

        // What a mouse wheel on Wayland sends for one notch: a notch of angle and the compositor's
        // 10-15 px. Taking the pixels moved the page 10 px a notch.
        function test_aWaylandNotchMovesAStepNotTheCompositorsPixels() {
            const list = findChild(shell, "shelves")
            const wheel = findChild(shell, "wheel")
            wheel.duration = 0
            const start = list.contentY
            wheel.scroll({ angleDelta: Qt.point(0, -120), pixelDelta: Qt.point(0, -10),
                           phase: Qt.NoScrollPhase, modifiers: Qt.NoModifier })
            tryCompare(list, "contentY", start + wheel.step, 2000)
        }

        // A touchpad gesture has phases; the page follows the fingers.
        function test_aTouchpadGestureFollowsTheFingers() {
            const list = findChild(shell, "shelves")
            const wheel = findChild(shell, "wheel")
            const start = list.contentY
            wheel.scroll({ angleDelta: Qt.point(0, -24), pixelDelta: Qt.point(0, -17),
                           phase: Qt.ScrollUpdate, modifiers: Qt.NoModifier })
            compare(list.contentY, start + 17)
        }

        // Turning back mid-glide went on the old way until the unfinished target ran out.
        function test_turningBackGoesBackFromWhereThePageIs() {
            const list = findChild(shell, "shelves")
            const wheel = findChild(shell, "wheel")
            const notch = angle => wheel.scroll({ angleDelta: Qt.point(0, angle), pixelDelta: Qt.point(0, 0),
                                                  phase: Qt.NoScrollPhase, modifiers: Qt.NoModifier })
            // Down the page first, so there is room to turn back into.
            wheel.duration = 0
            notch(-120)
            notch(-120)
            tryVerify(() => list.contentY >= 2 * wheel.step, 2000, "room to turn back")
            wheel.duration = 1000
            notch(-120)
            notch(-120)
            wait(50)
            const here = list.contentY
            notch(120)
            verify(wheel.goal < here, "the page turns back at once")
        }

        function test_theArrowsWalkTheHeroAndTheShelvesAndEnterOpensATitle() {
            const focused = () => shell.Window.activeFocusItem
            const strip = name => findChild(findChild(shell, name), "strip")
            const holds = name => strip(name).activeFocus
            // A shelf whose first page has not come yet is passed over.
            tryVerify(() => strip("shelf-movie/top/").count > 0 && strip("shelf-series/top/").count > 0,
                      5000, "both shelves filled")
            keyClick(Qt.Key_Down)
            verify(findChild(shell, "play").activeFocus, "Play first")
            keyClick(Qt.Key_Down)
            verify(holds("shelf-movie/top/"), "then the shelf over the hero")
            const first = focused().item.id
            keyClick(Qt.Key_Right)
            const second = focused().item.id
            verify(second !== first, "along the shelf")
            keyClick(Qt.Key_Down)
            verify(holds("shelf-series/top/"), "down to the next shelf")
            keyClick(Qt.Key_Up)
            verify(holds("shelf-movie/top/"), "and back up")

            const card = focused().item.id
            keyClick(Qt.Key_Return)
            compare(shell.page, "title")
            compare(findChild(shell, "title").item.id, card)
            keyClick(Qt.Key_Escape)
            compare(shell.page, "home")
        }

        // A shelf keeps the cards scrolled out of it for those scrolled in,
        // and one kept with the keyboard came back as another title with the
        // ring on it, for Enter to open.
        function test_aCardScrolledAwayGivesTheKeyboardToNoOtherTitle() {
            const row = findChild(findChild(shell, "shelf-movie/top/"), "strip")
            tryVerify(() => row.count > 0, 5000, "the shelf filled")
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Down)
            const first = shell.Window.activeFocusItem.item.id
            const at = row.focused
            const next = row.itemAtIndex(at + 1).item.id
            // A card at a time, so each one scrolled out is the next one in.
            for (let i = at + 1; i < row.count; ++i)
                row.place(i)
            tryVerify(() => row.firstShown() > 10, 2000, "the card scrolled away")
            const holder = shell.Window.activeFocusItem
            verify(!holder?.item || holder.item.id === first, "the keyboard is on " + holder?.item?.title)
            keyClick(Qt.Key_Right)
            compare(shell.Window.activeFocusItem.item.id, next, "on from the card it was on")
        }

        // A few screens of shelves stayed made so that one scrolled sideways
        // was where it was on the way back up. Now about one screen does, and
        // a shelf made again, scrolled back to or after the window was away,
        // starts where it was left.
        function test_aShelfMadeAgainIsWhereItWasScrolledSideways() {
            const strip = () => findChild(findChild(shell, "shelf-movie/top/"), "strip")
            tryVerify(() => strip().count >= 20, 5000, "the shelf filled")
            for (let i = 0; i < 12; ++i)
                mouseWheel(strip(), 400, 100, 0, -120, Qt.NoButton, Qt.ShiftModifier)
            const shown = strip().firstShown()
            verify(shown > 2, "scrolled sideways: " + shown)

            let gone = false
            shell.Component.destruction.connect(() => gone = true)
            shell.destroy()
            tryVerify(() => gone)
            shell = shellComponent.createObject(window, { navigation: navigation })
            tryVerify(() => strip()?.count >= 20, 5000, "the shelf made again")
            tryVerify(() => strip().firstShown() === shown, 2000, "where it was: " + strip().firstShown())
        }

        // Continue watching overlays the title (logo fallback when absent) and
        // a compact bar with episode and remaining minutes without "left".
        function test_continueCardIsCompactInsideTheBackdrop() {
            const show = fakeCore.read("items.json").find(item => item.kind === "series")
            fakeCore.answer("GET", "/api/v1/continue", 200, [{
                item: { id: show.id, kind: "series", title: show.title },
                next: { season: 1, episode: 2, position: 600, duration: 2400, watched: false,
                        updatedAt: "2026-09-01T00:00:00Z" },
                updatedAt: "2026-09-01T00:00:00Z",
            }])
            let gone = false
            shell.Component.destruction.connect(() => gone = true)
            shell.destroy()
            tryVerify(() => gone)
            navigation = createTemporaryObject(navigationComponent, window)
            shell = shellComponent.createObject(window, { navigation: navigation })
            const strip = () => {
                const row = findChild(shell, "shelf-/continue/")
                return row ? findChild(row, "strip") : null
            }
            tryVerify(() => !!strip()?.itemAtIndex(0), 5000, "continue card")
            const card = strip().itemAtIndex(0)
            verify(findChild(card, "resumeTitle").visible, "text fallback when no logo")
            compare(findChild(card, "resumeTitle").text, show.title)
            verify(findChild(card, "resumeBar").visible, "short progress bar")
            const where = findChild(card, "where").text
            verify(where.includes("S1 E2") && where.includes("30") && !where.includes("left"), where)
        }

        // The hero banner rotates with dots without rebuilding the shelves.
        function test_heroDotsSwitchAndRotateHero() {
            const dots = findChild(shell, "heroDots")
            tryVerify(() => dots?.visible, 2000, "hero dots visible")
            const first = findChild(shell, "home").home.hero.id
            const dot1 = findChild(dots, "heroDot-1")
            mouseMove(dot1)
            mouseClick(dot1)
            verify(findChild(shell, "home").home.hero.id !== first, "dot switched hero")
            compare(findChild(shell, "home").home.heroIndex, 1)

            const homePage = findChild(shell, "home")
            homePage.heroInterval = 20
            // Pointer hovering the hero pauses rotation; leaving resumes it.
            wait(60)
            compare(homePage.home.heroIndex, 1)
            mouseMove(shell, 10, shell.height - 10)
            tryVerify(() => homePage.home.heroIndex !== 1, 2000, "timer rotated hero")
        }
    }
}
