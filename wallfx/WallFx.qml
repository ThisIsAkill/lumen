// One screen's share of a wallpaper transition: the old and the new picture
// and the two maps, handed to the shader. `fx` is the Transition object of
// lumen-wallfx (main.cpp), which keeps the time for every screen at once.
//
// Based on WallpaperFx.qml from diegoMalagrida/pocket-dots, GPL-3.0
// (https://github.com/diegoMalagrida/pocket-dots).
import QtQuick

Item {
    id: root

    required property int index
    required property vector4d cropOld
    required property vector4d cropNew
    required property real outOld
    required property real outNew
    required property color bgOld
    required property color bgNew
    required property real seed

    // Faded in over the old wallpaper while showing the old wallpaper, and
    // out over the new one while showing the new one: nobody sees either.
    // This screen's own copy of the time and fade, handed over by fx when
    // its last frame is out (see Transition::push).
    property real localT: 0
    property real localFade: 0
    opacity: localFade

    // Already decoded, at the size Plasma loads them (see WallPlasma::place).
    Image { id: oldImg; visible: false; cache: false; source: "image://wallfx/old/" + root.index }
    Image { id: newImg; visible: false; cache: false; source: "image://wallfx/new/" + root.index }
    // The maps hold numbers, not colours: contagion's are read cell by cell
    // (no filtering), the outline's are interpolated on purpose.
    Image { id: fieldImg; visible: false; cache: false; smooth: fx.mode === 1
        source: "image://wallfx/field/" + root.index }
    Image { id: lineImg; visible: false; cache: false; source: "image://wallfx/line/" + root.index }

    ShaderEffect {
        anchors.fill: parent
        property var oldTex: oldImg
        property var newTex: newImg
        property var fieldTex: fieldImg
        property var lineTex: lineImg
        property real t: root.localT
        property real mode: fx.mode
        property real sw: root.width
        property real sh: root.height
        property real fw: Math.max(fieldImg.implicitWidth, 1)
        property real fh: Math.max(fieldImg.implicitHeight, 1)
        property real lw: Math.max(lineImg.implicitWidth, 1)
        property real lh: Math.max(lineImg.implicitHeight, 1)
        property real glow: 0.9
        property real lineW: 1.5
        property real sdRange: 16
        property real seed: root.seed
        property real outOld: root.outOld
        property real outNew: root.outNew
        property vector4d cropOld: root.cropOld
        property vector4d cropNew: root.cropNew
        property color bgOld: root.bgOld
        property color bgNew: root.bgNew
        property color ember: fx.ember
        property color ink: fx.ink
        fragmentShader: "qrc:/wallfx/wallfx.frag.qsb"
    }

    // Time is kept by the clock, not by counting frames: a dropped frame
    // must not make the transition longer.
    FrameAnimation {
        running: fx.animating
        onTriggered: fx.tick()
    }
}
