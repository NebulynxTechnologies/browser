package com.nebulynx.lynxion.model

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Color
import android.os.Build
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.ui.graphics.toArgb
import org.mozilla.geckoview.GeckoSession

data class LynxionSettings(
    var themeMode: String = "system",          // "dark", "light", "system"
    var accentColor: String = "blue",          // "blue", "purple", "pink", "red", "orange", "yellow", "green", "graphite"
    var accentTint: Boolean = false,
    var showHomeButton: Boolean = false,
    var compactDockOnScroll: Boolean = true,
    var searchEngine: String = "DuckDuckGo",
    var restoreSessionOnStartup: Boolean = false,
    var defaultPageZoom: Double = 1.0,
    var smoothScrolling: Boolean = true,
    var loadsImages: Boolean = true,

    // Performance, Languages & Accessibility
    var liquidGlass: Boolean = true,
    var backgroundTabThrottling: Boolean = true,
    var dnsPrefetch: Boolean = false,
    var preferredLanguage: String = "en-US",
    var minimumFontSize: Int = 0,
    var reduceMotion: Boolean = false,
    var highContrastWeb: Boolean = false,
    var askWhereToSave: Boolean = false,

    // Privacy & LibreWolf defaults (cookies & data saved by default with toggles)
    var saveCookiesAndData: Boolean = true,
    var clearOnExit: Boolean = false,
    var cookiePolicy: String = "block_third_party", // allow_all, block_third_party, block_all
    var httpsOnlyMode: Boolean = false,
    var stripTrackingParams: Boolean = true,
    var resistFingerprinting: Boolean = false,
    var blockWebRtcLeak: Boolean = false,
    var doNotTrack: Boolean = true,
    var javascriptEnabled: Boolean = true,
    var spoofTimezoneUtc: Boolean = false,
    var blockBatteryAndSensors: Boolean = false,
    var referrerTrimming: Boolean = true,
    var blockPingAndBeacon: Boolean = true,

    // Adblock (uBO / Brave / Opera)
    var adblockEnabled: Boolean = true,
    var adblockLevel: String = "standard",     // standard, aggressive, off
    var cosmeticFiltering: Boolean = true,
    var antiAdblockDefusal: Boolean = true,
    var trackerAndCnameBlocking: Boolean = true,
    var popupAndRedirectBlocking: Boolean = true,
    var customFilters: String = "",
    var shieldsPausedHosts: String = "",

    // Vaults
    var savePasswords: Boolean = true,
    var saveAddresses: Boolean = true,

    // New Tab & Experiments
    var showNtpShortcuts: Boolean = true,
    var showNtpMediaPlayer: Boolean = false,
    var readerViewExperiment: Boolean = false,
    var extraCommandPalette: Boolean = true,
    var mediaDownloader: Boolean = false,
    var mediaPlayerEnabled: Boolean = false,
    var drmSupport: Boolean = false,
    var desktopModeDefault: Boolean = false,
    var extensionsEnabled: Boolean = false,
    var firefoxAddonsWip: Boolean = true,
    var materialYouColors: Boolean = false,
    var searchSuggestionsEnabled: Boolean = true,
    var tabGroupsEnabled: Boolean = true,
    var desktopUiInDesktopEnv: Boolean = true,
    var remoteDebugging: Boolean = false,
    var tabGridColumns: Int = 2,
    var autoUpdateEnabled: Boolean = true
)

data class BrowserProfile(
    val id: String,
    var name: String,
    var avatarColor: String,
    var avatarInitial: String
)

data class BookmarkRecord(
    val title: String,
    val url: String
)

data class HistoryRecord(
    val title: String,
    val url: String,
    val timestampMs: Long
)

data class DownloadRecord(
    val id: Long,
    val filename: String,
    val url: String,
    val localPath: String,
    var status: String
)

data class SavedPassword(
    val id: String,
    val origin: String,
    val username: String,
    val password: String
)

data class SavedAddress(
    val id: String,
    val fullName: String,
    val street: String,
    val cityStateZip: String,
    val phone: String,
    val email: String
)

data class TabGroupRecord(
    val id: String,
    var name: String,
    var colorHex: String = "#3B82F6",
    var collapsed: Boolean = false
)

data class MediaStreamOption(
    val label: String,
    val url: String,
    val quality: String,
    val kind: String
)

data class ActiveMediaInfo(
    val hasMedia: Boolean = false,
    val playing: Boolean = false,
    val muted: Boolean = false,
    val volume: Double = 0.85,
    val currentTime: Double = 0.0,
    val duration: Double = 0.0,
    val title: String = "",
    val sourceUrl: String = ""
)

data class TabRecord(
    val id: Long,
    val session: GeckoSession,
    val isPrivate: Boolean,
    var title: String = if (isPrivate) "Private Tab" else "New Tab",
    var url: String = "lynxion://newtab",
    var canGoBack: Boolean = false,
    var canGoForward: Boolean = false,
    var isLoading: Boolean = false,
    var progress: Int = 0,
    var blockedCount: Int = 0,
    var desktopMode: Boolean = false,
    var groupId: String? = null,
    var thumbnail: Bitmap? = null
)

data class ThemePalette(
    val light: Boolean,
    val accentColor: Int,
    val accentHex: String,
    val bgPrimary: Int,
    val surface: Int,
    val surfaceElevated: Int,
    val border: Int,
    val textPrimary: Int,
    val textMuted: Int
)

object LynxionTheme {
    const val VERSION = "0.2.0"
    const val STAGE_LABEL = "Alpha"
    const val COPYRIGHT = "Copyright © 2022 - 2027 Nebulynx Technologies. All rights reserved."
    const val GITHUB_RELEASES_API = "https://api.github.com/repos/NebulynxTechnologies/browser/releases/latest"
    const val GITHUB_RELEASES_HTML = "https://github.com/NebulynxTechnologies/browser/releases"

    fun resolveAccent(name: String): Pair<Int, String> = when (name.lowercase()) {
        "purple", "violet" -> Color.parseColor("#8B5CF6") to "#8B5CF6"
        "pink", "rose" -> Color.parseColor("#EC4899") to "#EC4899"
        "red" -> Color.parseColor("#EF4444") to "#EF4444"
        "orange", "amber" -> Color.parseColor("#F59E0B") to "#F59E0B"
        "yellow" -> Color.parseColor("#EAB308") to "#EAB308"
        "green", "emerald" -> Color.parseColor("#10B981") to "#10B981"
        "graphite" -> Color.parseColor("#71717A") to "#71717A"
        else -> Color.parseColor("#3B82F6") to "#3B82F6"
    }

    fun palette(light: Boolean, settings: LynxionSettings, context: Context? = null): ThemePalette {
        if (settings.materialYouColors && context != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val scheme = if (light) dynamicLightColorScheme(context) else dynamicDarkColorScheme(context)
            val accInt = scheme.primary.toArgb()
            val accHex = String.format("#%06X", 0xFFFFFF and accInt)
            return ThemePalette(
                light = light,
                accentColor = accInt,
                accentHex = accHex,
                bgPrimary = scheme.background.toArgb(),
                surface = scheme.surface.toArgb(),
                surfaceElevated = scheme.surfaceVariant.toArgb(),
                border = scheme.outline.toArgb(),
                textPrimary = scheme.onBackground.toArgb(),
                textMuted = scheme.onSurfaceVariant.toArgb()
            )
        }
        val (accInt, accHex) = resolveAccent(settings.accentColor)
        return if (light) {
            val bg = if (settings.accentTint) tintColor(Color.parseColor("#F4F4F6"), accInt, 0.08f) else Color.parseColor("#F4F4F6")
            ThemePalette(
                light = true,
                accentColor = accInt,
                accentHex = accHex,
                bgPrimary = bg,
                surface = Color.parseColor("#FFFFFF"),
                surfaceElevated = Color.parseColor("#EAEAEF"),
                border = Color.parseColor("#D4D4DC"),
                textPrimary = Color.parseColor("#16161A"),
                textMuted = Color.parseColor("#6B6B76")
            )
        } else {
            val bg = if (settings.accentTint) tintColor(Color.parseColor("#141416"), accInt, 0.09f) else Color.parseColor("#141416")
            ThemePalette(
                light = false,
                accentColor = accInt,
                accentHex = accHex,
                bgPrimary = bg,
                surface = Color.parseColor("#1D1D20"),
                surfaceElevated = Color.parseColor("#27272B"),
                border = Color.parseColor("#2E2E34"),
                textPrimary = Color.parseColor("#F4F4F6"),
                textMuted = Color.parseColor("#9A9AA4")
            )
        }
    }

    private fun tintColor(base: Int, accent: Int, ratio: Float): Int {
        val inv = 1f - ratio
        val r = (Color.red(base) * inv + Color.red(accent) * ratio).toInt().coerceIn(0, 255)
        val g = (Color.green(base) * inv + Color.green(accent) * ratio).toInt().coerceIn(0, 255)
        val b = (Color.blue(base) * inv + Color.blue(accent) * ratio).toInt().coerceIn(0, 255)
        return Color.rgb(r, g, b)
    }
}
