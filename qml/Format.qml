pragma Singleton
import QtQuick

QtObject {
    function duration(seconds) {
        const m = Math.floor(seconds / 60)
        if (m < 1) return qsTr("under a minute")
        if (m < 60) return qsTr("%1 min").arg(m)
        return m % 60 && m < 6000 ? qsTr("%1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60) : qsTr("%1 h").arg(Math.floor(m / 60))
    }
    function day(date) {
        const start = d => new Date(d.getFullYear(), d.getMonth(), d.getDate())
        const days = Math.round((start(new Date()) - start(date)) / 86400000)
        return days <= 0 ? qsTr("today") : days === 1 ? qsTr("yesterday") : days < 7 ? qsTr("%1 days ago").arg(days)
             : Qt.formatDate(date, date.getFullYear() === new Date().getFullYear() ? "d MMM" : "d MMM yyyy")
    }
    function played(last, seconds) {
        if (!last || isNaN(last.getTime())) return qsTr("Not played yet")
        return qsTr("Played %1, %2 in total").arg(day(last)).arg(duration(seconds))
    }
    function memory(mb) { return mb % 1024 === 0 ? qsTr("%1 GB").arg(mb / 1024) : qsTr("%1 GB").arg((mb / 1024).toFixed(1)) }
}
