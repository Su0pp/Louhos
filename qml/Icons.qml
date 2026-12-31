pragma Singleton
import QtQuick

// Material Design glyphs from JetBrainsMono Nerd Font (nf-md-*).
QtObject {
    function g(cp) { return String.fromCodePoint(cp) }
    readonly property string back:     g(0xF004D)
    readonly property string plus:     g(0xF0415)
    readonly property string close:    g(0xF0156)
    readonly property string search:   g(0xF0349)
    readonly property string check:    g(0xF012C)
    readonly property string play:     g(0xF040A)
    readonly property string stop:     g(0xF04DB)
    readonly property string settings: g(0xF0493)
    readonly property string account:  g(0xF0004)
    readonly property string cube:     g(0xF01A7)
    readonly property string folder:   g(0xF0770)
    readonly property string trash:    g(0xF0A7A)
    readonly property string repair:   g(0xF0565)
    readonly property string refresh:  g(0xF0450)
    readonly property string copy:     g(0xF018F)
    readonly property string alert:    g(0xF05D6)
    readonly property string signOut:  g(0xF0343)
    readonly property string pencil:   g(0xF03EB)

    readonly property string puzzle:   g(0xF0431)
    readonly property string brush:    g(0xF00E3)
    readonly property string shader:   g(0xF00E0)
    readonly property string web:      g(0xF03CC)

    readonly property string box:      g(0xF03D6)
    readonly property string importIn: g(0xF02FA)
    readonly property string update:   g(0xF06B0)

    readonly property string world:    g(0xF01E7)
    readonly property string archive:  g(0xF003C)
    readonly property string image:    g(0xF02E9)
    readonly property string forward:  g(0xF0054)
    readonly property string logText:  g(0xF09EE)

    readonly property string checklist: g(0xF0756)
    readonly property string up:       g(0xF005D)
    readonly property string down:     g(0xF0045)
    readonly property string chart:    g(0xF0128)
    readonly property string blueprint: g(0xF0821)
    readonly property string shirt:    g(0xF0A7B)
    readonly property string server:   g(0xF048B)
    readonly property string people:   g(0xF0849)
    readonly property string more:     g(0xF01D9)
    readonly property string lock:     g(0xF033E)
    readonly property string filter:   g(0xF0232)
    readonly property string clock:    g(0xF02DA)
    readonly property string share:    g(0xF0497)
    readonly property string export_:  g(0xF0207)
    readonly property string undo:     g(0xF054C)

    readonly property string clipboard: g(0xF014E)
    readonly property string layers:   g(0xF0328)
    readonly property string sort:     g(0xF04BF)
    readonly property string tag:      g(0xF04F9)
    readonly property string disk:     g(0xF02CA)
    readonly property string speed:    g(0xF04C5)

    readonly property string chevronDown: g(0xF0140)

    // What an instance can look like
    readonly property var art: [0xF08B7, 0xF04E5, 0xF01A7, 0xF0531, 0xF011A, 0xF024A, 0xF0238, 0xF0463, 0xF01C8, 0xF018B,
                                0xF0CC6, 0xF023A, 0xF07DF, 0xF0594, 0xF0717, 0xF0498].map(c => g(c))
    readonly property var colours: ["blue", "magenta", "cyan", "green", "orange", "yellow", "red", "teal"]
    function colour(name) { return Theme[colours.includes(name) ? name : "blue"] }
}
