pragma Singleton

import QtQuick

QtObject {
    property bool lightTheme: false

    readonly property color background: lightTheme ? "#edf2f8" : "#0b1120"
    readonly property color header: lightTheme ? "#ffffff" : "#0e1728"
    readonly property color panelColor: lightTheme ? "#ffffff" : "#111a2d"
    readonly property color panelBorder: lightTheme ? "#cdd8e6" : "#22304a"
    readonly property color primaryText: lightTheme ? "#14243a" : "#edf4ff"
    readonly property color secondaryText: lightTheme ? "#49617a" : "#8fa2c2"
    readonly property color cyan: lightTheme ? "#00756f" : "#32d6c9"
    readonly property color warning: lightTheme ? "#985200" : "#ffb648"
    readonly property color danger: lightTheme ? "#b51e40" : "#ff5d73"
    readonly property color normal: lightTheme ? "#107343" : "#58d68d"
    readonly property color sampleAccent: lightTheme ? "#3957bb" : "#6f8cff"
    readonly property color logoBackground: lightTheme ? "#dff4f3" : "#173e49"
    readonly property color onlineBackground: lightTheme ? "#e1f5ea" : "#143a38"
    readonly property color offlineBackground: lightTheme ? "#e7edf5" : "#2b3343"
    readonly property color onlineBorder: lightTheme ? "#82c9a8" : "#245e59"
    readonly property color offlineBorder: lightTheme ? "#b8c6d9" : "#435069"
    readonly property color errorBackground: lightTheme ? "#ffe9ee" : "#381d2a"
    readonly property color alarmBackground: lightTheme ? "#fff1f4" : "#291724"
    readonly property color alarmBorder: lightTheme ? "#ed9aad" : "#763044"
    readonly property color chartGrid: lightTheme ? "#dbe4ef" : "#26354f"
    readonly property color chartLabels: lightTheme ? "#526983" : "#778ba9"
    readonly property color inputBackground: lightTheme ? "#ffffff" : "#0b1426"
    readonly property color inputBorder: lightTheme ? "#a5b6cc" : "#354966"
    readonly property color stopBackground: lightTheme ? "#ffe7eb" : "#482232"
    readonly property color stopText: lightTheme ? "#a81536" : "#ff97a6"
    readonly property color stopBorder: lightTheme ? "#d5778c" : "#944053"
    readonly property color disabledBackground: lightTheme ? "#e9eef4" : "#172237"
    readonly property color disabledText: lightTheme ? "#64768b" : "#8598b5"

    readonly property int controlHeight: 44
    readonly property int controlRadius: 9
    readonly property int controlFontSize: 14
    readonly property int animationDuration: 150
    readonly property int panelRadius: 16
    readonly property int panelPadding: 20
}
