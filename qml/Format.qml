pragma Singleton
import QtQuick

import Louhos

QtObject {
    function versionLine(version, loader, loaderVersion) { return "Minecraft " + (version || "") + (loader ? ", " + Core.loaders.title(loader) + (loaderVersion ? " " + loaderVersion : "") : "") }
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
    // "Unpacking, 93%"
    function progress(game) {
        const s = game.status || qsTr("Preparing")
        return game.progress > 0 && !s.includes("%") ? qsTr("%1, %2%").arg(s).arg(Math.floor(game.progress * 100)) : s
    }
    function big(n) { return n >= 1e6 ? (n / 1e6).toFixed(n < 1e7 ? 1 : 0) + " M" : n >= 1e3 ? Math.round(n / 1e3) + " k" : String(n) }
    function count(n) { return n >= 1e7 ? (n / 1e6).toFixed(n < 1e8 ? 1 : 0) + " M" : Math.round(n).toString().replace(/\B(?=(\d{3})+$)/g, "\u00a0") }
    function distance(m) { return m < 1000 ? qsTr("%1 m").arg(Math.round(m)) : m < 1e5 ? qsTr("%1 km").arg((m / 1000).toFixed(1)) : qsTr("%1 km").arg(count(m / 1000)) }
    function graphicsNote(g) { return g === "opengl" ? qsTr("The older way of drawing. Most shaders need it.") : g === "vulkan" ? qsTr("The newer way of drawing. Not every mod works with it yet.") : qsTr("What's picked in Minecraft's video settings") }
    function memory(mb) { return qsTr("%1 GB").arg(Number((mb / 1024).toFixed(2))) }
    function windowNote(mode) {
        return mode === "windowed" ? qsTr("A tiling window manager may still pick its own size.") : mode === "fullscreen" ? qsTr("At your screen's own resolution") : ""
    }
    // Data packs came with 1.13, in the snapshot 17w43a
    function hasDataPacks(version) {
        const r = /^1\.(\d+)/.exec(version || ""), s = /^(\d\d)w(\d\d)/.exec(version || "")
        return r ? Number(r[1]) >= 13 : s ? Number(s[1]) * 100 + Number(s[2]) >= 1743 : /^\d/.test(version || "")
    }
    // Starting right on a server works since 1.6
    function canJoin(game) {
        const r = /^1\.(\d+)/.exec(game.version || "")
        return !(game.type || "").startsWith("old_") && (!r || Number(r[1]) >= 6)
    }
    // The versions someone skips by going from one to another: list is newest first. Going back, only that one.
    function since(list, from, to) {
        if (!to) return []
        const a = list.findIndex(v => v.id === to), b = list.findIndex(v => v.id === from)
        if (a < 0 || b <= a) return [to]
        return list.slice(a, b).filter(v => v.id === to || (v.fits !== false && v.stable)).map(v => v.id)
    }
    function size(n) { return n >= 1e9 ? qsTr("%1 GB").arg((n / 1e9).toFixed(n < 1e10 ? 1 : 0)) : n >= 1e6 ? qsTr("%1 MB").arg(Math.round(n / 1e6)) : n > 0 ? qsTr("under 1 MB") : qsTr("Nothing") }
}
