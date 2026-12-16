package com.nebulynx.lynxion.storage

import android.content.Context
import android.net.Uri
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import com.nebulynx.lynxion.model.*
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.URLEncoder
import java.nio.charset.StandardCharsets
import java.security.KeyStore
import java.util.UUID
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

class LynxionStorage(private val context: Context) {

    private val rootDir = File(context.filesDir, "lynxion_data").apply { mkdirs() }
    private val profilesFile = File(rootDir, "profiles.json")

    val profiles = mutableListOf<BrowserProfile>()
    var activeProfileId: String = "default"
        private set

    var settings = LynxionSettings()
    val bookmarks = mutableListOf<BookmarkRecord>()
    val history = mutableListOf<HistoryRecord>()
    val downloads = mutableListOf<DownloadRecord>()
    val passwords = mutableListOf<SavedPassword>()
    val addresses = mutableListOf<SavedAddress>()

    var blockedAdsTotal: Long = 0
        private set

    init {
        loadProfiles()
        loadActiveProfileData()
    }

    fun activeProfile(): BrowserProfile =
        profiles.firstOrNull { it.id == activeProfileId } ?: profiles.first()

    private fun profileDir(id: String): File =
        File(File(rootDir, "profiles"), id).apply { mkdirs() }

    private fun loadProfiles() {
        profiles.clear()
        if (profilesFile.exists()) {
            try {
                val obj = JSONObject(profilesFile.readText())
                activeProfileId = obj.optString("activeId", "default")
                val arr = obj.optJSONArray("profiles") ?: JSONArray()
                for (i in 0 until arr.length()) {
                    val p = arr.getJSONObject(i)
                    profiles.add(
                        BrowserProfile(
                            id = p.optString("id", "default"),
                            name = p.optString("name", "Personal"),
                            avatarColor = p.optString("avatarColor", "#3B82F6"),
                            avatarInitial = p.optString("avatarInitial", "P")
                        )
                    )
                }
            } catch (_: Exception) {}
        }
        if (profiles.isEmpty()) {
            profiles.add(BrowserProfile("default", "Personal", "#3B82F6", "P"))
            activeProfileId = "default"
            saveProfiles()
        }
    }

    fun saveProfiles() {
        val obj = JSONObject()
        obj.put("activeId", activeProfileId)
        val arr = JSONArray()
        for (p in profiles) {
            arr.put(JSONObject().apply {
                put("id", p.id)
                put("name", p.name)
                put("avatarColor", p.avatarColor)
                put("avatarInitial", p.avatarInitial)
            })
        }
        obj.put("profiles", arr)
        profilesFile.writeText(obj.toString(2))
    }

    fun createProfile(name: String, color: String): BrowserProfile {
        val clean = name.trim().ifEmpty { "Profile ${profiles.size + 1}" }
        val id = "prof_" + System.currentTimeMillis()
        val p = BrowserProfile(id, clean, color.ifEmpty { "#8B5CF6" }, clean.first().uppercaseChar().toString())
        profiles.add(p)
        activeProfileId = p.id
        saveProfiles()
        loadActiveProfileData()
        return p
    }

    fun switchProfile(id: String) {
        if (profiles.none { it.id == id }) return
        activeProfileId = id
        saveProfiles()
        loadActiveProfileData()
    }

    private fun loadActiveProfileData() {
        val dir = profileDir(activeProfileId)
        settings = LynxionSettings()
        val sf = File(dir, "settings.json")
        if (sf.exists()) {
            try {
                val o = JSONObject(sf.readText())
                settings.themeMode = o.optString("themeMode", settings.themeMode)
                settings.accentColor = o.optString("accentColor", settings.accentColor)
                settings.accentTint = o.optBoolean("accentTint", settings.accentTint)
                settings.showHomeButton = o.optBoolean("showHomeButton", settings.showHomeButton)
                settings.compactDockOnScroll = o.optBoolean("compactDockOnScroll", settings.compactDockOnScroll)
                settings.searchEngine = o.optString("searchEngine", settings.searchEngine)
                settings.restoreSessionOnStartup = o.optBoolean("restoreSessionOnStartup", settings.restoreSessionOnStartup)
                settings.defaultPageZoom = o.optDouble("defaultPageZoom", settings.defaultPageZoom)
                settings.smoothScrolling = o.optBoolean("smoothScrolling", settings.smoothScrolling)
                settings.saveCookiesAndData = o.optBoolean("saveCookiesAndData", settings.saveCookiesAndData)
                settings.clearOnExit = o.optBoolean("clearOnExit", settings.clearOnExit)
                settings.cookiePolicy = o.optString("cookiePolicy", settings.cookiePolicy)
                settings.httpsOnlyMode = o.optBoolean("httpsOnlyMode", settings.httpsOnlyMode)
                settings.stripTrackingParams = o.optBoolean("stripTrackingParams", settings.stripTrackingParams)
                settings.resistFingerprinting = o.optBoolean("resistFingerprinting", settings.resistFingerprinting)
                settings.blockWebRtcLeak = o.optBoolean("blockWebRtcLeak", settings.blockWebRtcLeak)
                settings.doNotTrack = o.optBoolean("doNotTrack", settings.doNotTrack)
                settings.javascriptEnabled = o.optBoolean("javascriptEnabled", settings.javascriptEnabled)
                settings.spoofTimezoneUtc = o.optBoolean("spoofTimezoneUtc", settings.spoofTimezoneUtc)
                settings.blockBatteryAndSensors = o.optBoolean("blockBatteryAndSensors", settings.blockBatteryAndSensors)
                settings.referrerTrimming = o.optBoolean("referrerTrimming", settings.referrerTrimming)
                settings.blockPingAndBeacon = o.optBoolean("blockPingAndBeacon", settings.blockPingAndBeacon)
                settings.adblockEnabled = o.optBoolean("adblockEnabled", settings.adblockEnabled)
                settings.adblockLevel = o.optString("adblockLevel", settings.adblockLevel)
                settings.cosmeticFiltering = o.optBoolean("cosmeticFiltering", settings.cosmeticFiltering)
                settings.antiAdblockDefusal = o.optBoolean("antiAdblockDefusal", settings.antiAdblockDefusal)
                settings.trackerAndCnameBlocking = o.optBoolean("trackerAndCnameBlocking", settings.trackerAndCnameBlocking)
                settings.popupAndRedirectBlocking = o.optBoolean("popupAndRedirectBlocking", settings.popupAndRedirectBlocking)
                settings.customFilters = o.optString("customFilters", settings.customFilters)
                settings.shieldsPausedHosts = o.optString("shieldsPausedHosts", settings.shieldsPausedHosts)
                settings.savePasswords = o.optBoolean("savePasswords", settings.savePasswords)
                settings.saveAddresses = o.optBoolean("saveAddresses", settings.saveAddresses)
                settings.showNtpShortcuts = o.optBoolean("showNtpShortcuts", settings.showNtpShortcuts)
                settings.showNtpMediaPlayer = o.optBoolean("showNtpMediaPlayer", settings.showNtpMediaPlayer)
                settings.readerViewExperiment = o.optBoolean("readerViewExperiment", settings.readerViewExperiment)
                settings.mediaDownloader = o.optBoolean("mediaDownloader", settings.mediaDownloader)
                settings.mediaPlayerEnabled = o.optBoolean("mediaPlayerEnabled", settings.mediaPlayerEnabled)
                settings.drmSupport = o.optBoolean("drmSupport", settings.drmSupport)
                settings.desktopModeDefault = o.optBoolean("desktopModeDefault", settings.desktopModeDefault)
                settings.extensionsEnabled = o.optBoolean("extensionsEnabled", settings.extensionsEnabled)
                settings.tabGridColumns = o.optInt("tabGridColumns", settings.tabGridColumns).coerceIn(2, 3)
                settings.autoUpdateEnabled = o.optBoolean("autoUpdateEnabled", settings.autoUpdateEnabled)
                blockedAdsTotal = o.optLong("blockedAdsTotal", 0L)
            } catch (_: Exception) {}
        }

        bookmarks.clear()
        val bf = File(dir, "bookmarks.json")
        if (bf.exists()) {
            try {
                val arr = JSONArray(bf.readText())
                for (i in 0 until arr.length()) {
                    val b = arr.getJSONObject(i)
                    bookmarks.add(BookmarkRecord(b.optString("title"), b.optString("url")))
                }
            } catch (_: Exception) {}
        }

        history.clear()
        val hf = File(dir, "history.json")
        if (hf.exists()) {
            try {
                val arr = JSONArray(hf.readText())
                for (i in 0 until arr.length()) {
                    val h = arr.getJSONObject(i)
                    history.add(HistoryRecord(h.optString("title"), h.optString("url"), h.optLong("ts")))
                }
            } catch (_: Exception) {}
        }

        downloads.clear()
        val df = File(dir, "downloads.json")
        if (df.exists()) {
            try {
                val arr = JSONArray(df.readText())
                for (i in 0 until arr.length()) {
                    val d = arr.getJSONObject(i)
                    downloads.add(DownloadRecord(d.optLong("id"), d.optString("filename"), d.optString("url"), d.optString("localPath"), d.optString("status", "completed")))
                }
            } catch (_: Exception) {}
        }

        loadEncryptedVaults(dir)
    }

    fun saveSettings() {
        val dir = profileDir(activeProfileId)
        val o = JSONObject().apply {
            put("themeMode", settings.themeMode)
            put("accentColor", settings.accentColor)
            put("accentTint", settings.accentTint)
            put("showHomeButton", settings.showHomeButton)
            put("compactDockOnScroll", settings.compactDockOnScroll)
            put("searchEngine", settings.searchEngine)
            put("restoreSessionOnStartup", settings.restoreSessionOnStartup)
            put("defaultPageZoom", settings.defaultPageZoom)
            put("smoothScrolling", settings.smoothScrolling)
            put("saveCookiesAndData", settings.saveCookiesAndData)
            put("clearOnExit", settings.clearOnExit)
            put("cookiePolicy", settings.cookiePolicy)
            put("httpsOnlyMode", settings.httpsOnlyMode)
            put("stripTrackingParams", settings.stripTrackingParams)
            put("resistFingerprinting", settings.resistFingerprinting)
            put("blockWebRtcLeak", settings.blockWebRtcLeak)
            put("doNotTrack", settings.doNotTrack)
            put("javascriptEnabled", settings.javascriptEnabled)
            put("spoofTimezoneUtc", settings.spoofTimezoneUtc)
            put("blockBatteryAndSensors", settings.blockBatteryAndSensors)
            put("referrerTrimming", settings.referrerTrimming)
            put("blockPingAndBeacon", settings.blockPingAndBeacon)
            put("adblockEnabled", settings.adblockEnabled)
            put("adblockLevel", settings.adblockLevel)
            put("cosmeticFiltering", settings.cosmeticFiltering)
            put("antiAdblockDefusal", settings.antiAdblockDefusal)
            put("trackerAndCnameBlocking", settings.trackerAndCnameBlocking)
            put("popupAndRedirectBlocking", settings.popupAndRedirectBlocking)
            put("customFilters", settings.customFilters)
            put("shieldsPausedHosts", settings.shieldsPausedHosts)
            put("savePasswords", settings.savePasswords)
            put("saveAddresses", settings.saveAddresses)
            put("showNtpShortcuts", settings.showNtpShortcuts)
            put("showNtpMediaPlayer", settings.showNtpMediaPlayer)
            put("readerViewExperiment", settings.readerViewExperiment)
            put("mediaDownloader", settings.mediaDownloader)
            put("mediaPlayerEnabled", settings.mediaPlayerEnabled)
            put("drmSupport", settings.drmSupport)
            put("desktopModeDefault", settings.desktopModeDefault)
            put("extensionsEnabled", settings.extensionsEnabled)
            put("tabGridColumns", settings.tabGridColumns)
            put("autoUpdateEnabled", settings.autoUpdateEnabled)
            put("blockedAdsTotal", blockedAdsTotal)
        }
        File(dir, "settings.json").writeText(o.toString(2))
    }

    fun applySettingsPatch(patch: JSONObject) {
        val keys = patch.keys()
        while (keys.hasNext()) {
            when (val k = keys.next()) {
                "themeMode" -> settings.themeMode = patch.optString(k, settings.themeMode)
                "accentColor" -> settings.accentColor = patch.optString(k, settings.accentColor)
                "accentTint" -> settings.accentTint = patch.optBoolean(k, settings.accentTint)
                "showHomeButton" -> settings.showHomeButton = patch.optBoolean(k, settings.showHomeButton)
                "compactDockOnScroll" -> settings.compactDockOnScroll = patch.optBoolean(k, settings.compactDockOnScroll)
                "searchEngine" -> settings.searchEngine = patch.optString(k, settings.searchEngine)
                "restoreSessionOnStartup" -> settings.restoreSessionOnStartup = patch.optBoolean(k, settings.restoreSessionOnStartup)
                "defaultPageZoom" -> settings.defaultPageZoom = patch.optDouble(k, settings.defaultPageZoom)
                "smoothScrolling" -> settings.smoothScrolling = patch.optBoolean(k, settings.smoothScrolling)
                "saveCookiesAndData" -> settings.saveCookiesAndData = patch.optBoolean(k, settings.saveCookiesAndData)
                "clearOnExit" -> settings.clearOnExit = patch.optBoolean(k, settings.clearOnExit)
                "cookiePolicy" -> settings.cookiePolicy = patch.optString(k, settings.cookiePolicy)
                "httpsOnlyMode" -> settings.httpsOnlyMode = patch.optBoolean(k, settings.httpsOnlyMode)
                "stripTrackingParams" -> settings.stripTrackingParams = patch.optBoolean(k, settings.stripTrackingParams)
                "resistFingerprinting" -> settings.resistFingerprinting = patch.optBoolean(k, settings.resistFingerprinting)
                "blockWebRtcLeak" -> settings.blockWebRtcLeak = patch.optBoolean(k, settings.blockWebRtcLeak)
                "doNotTrack" -> settings.doNotTrack = patch.optBoolean(k, settings.doNotTrack)
                "javascriptEnabled" -> settings.javascriptEnabled = patch.optBoolean(k, settings.javascriptEnabled)
                "spoofTimezoneUtc" -> settings.spoofTimezoneUtc = patch.optBoolean(k, settings.spoofTimezoneUtc)
                "blockBatteryAndSensors" -> settings.blockBatteryAndSensors = patch.optBoolean(k, settings.blockBatteryAndSensors)
                "referrerTrimming" -> settings.referrerTrimming = patch.optBoolean(k, settings.referrerTrimming)
                "blockPingAndBeacon" -> settings.blockPingAndBeacon = patch.optBoolean(k, settings.blockPingAndBeacon)
                "adblockEnabled" -> settings.adblockEnabled = patch.optBoolean(k, settings.adblockEnabled)
                "adblockLevel" -> settings.adblockLevel = patch.optString(k, settings.adblockLevel)
                "cosmeticFiltering" -> settings.cosmeticFiltering = patch.optBoolean(k, settings.cosmeticFiltering)
                "antiAdblockDefusal" -> settings.antiAdblockDefusal = patch.optBoolean(k, settings.antiAdblockDefusal)
                "trackerAndCnameBlocking" -> settings.trackerAndCnameBlocking = patch.optBoolean(k, settings.trackerAndCnameBlocking)
                "popupAndRedirectBlocking" -> settings.popupAndRedirectBlocking = patch.optBoolean(k, settings.popupAndRedirectBlocking)
                "customFilters" -> settings.customFilters = patch.optString(k, settings.customFilters)
                "shieldsPausedHosts" -> settings.shieldsPausedHosts = patch.optString(k, settings.shieldsPausedHosts)
                "savePasswords" -> settings.savePasswords = patch.optBoolean(k, settings.savePasswords)
                "saveAddresses" -> settings.saveAddresses = patch.optBoolean(k, settings.saveAddresses)
                "showNtpShortcuts" -> settings.showNtpShortcuts = patch.optBoolean(k, settings.showNtpShortcuts)
                "showNtpMediaPlayer" -> settings.showNtpMediaPlayer = patch.optBoolean(k, settings.showNtpMediaPlayer)
                "readerViewExperiment" -> settings.readerViewExperiment = patch.optBoolean(k, settings.readerViewExperiment)
                "mediaDownloader" -> settings.mediaDownloader = patch.optBoolean(k, settings.mediaDownloader)
                "mediaPlayerEnabled" -> settings.mediaPlayerEnabled = patch.optBoolean(k, settings.mediaPlayerEnabled)
                "drmSupport" -> settings.drmSupport = patch.optBoolean(k, settings.drmSupport)
                "desktopModeDefault" -> settings.desktopModeDefault = patch.optBoolean(k, settings.desktopModeDefault)
                "extensionsEnabled" -> settings.extensionsEnabled = patch.optBoolean(k, settings.extensionsEnabled)
                "tabGridColumns" -> settings.tabGridColumns = patch.optInt(k, settings.tabGridColumns).coerceIn(2, 3)
                "autoUpdateEnabled" -> settings.autoUpdateEnabled = patch.optBoolean(k, settings.autoUpdateEnabled)
            }
        }
        saveSettings()
    }

    fun toggleBookmark(title: String, url: String): Boolean {
        val idx = bookmarks.indexOfFirst { it.url == url }
        val added: Boolean
        if (idx >= 0) {
            bookmarks.removeAt(idx)
            added = false
        } else {
            bookmarks.add(0, BookmarkRecord(title.ifBlank { url }, url))
            added = true
        }
        saveBookmarks()
        return added
    }

    fun isBookmarked(url: String): Boolean = bookmarks.any { it.url == url }

    fun saveBookmarks() {
        val arr = JSONArray()
        for (b in bookmarks) {
            arr.put(JSONObject().apply { put("title", b.title); put("url", b.url) })
        }
        File(profileDir(activeProfileId), "bookmarks.json").writeText(arr.toString(2))
    }

    fun recordVisit(title: String, url: String, isPrivate: Boolean) {
        if (isPrivate || url.startsWith("lynxion://") || url.startsWith("about:") || url.startsWith("data:")) return
        history.removeAll { it.url == url }
        history.add(0, HistoryRecord(title.ifBlank { url }, url, System.currentTimeMillis()))
        if (history.size > 300) history.subList(300, history.size).clear()
        saveHistory()
    }

    fun clearHistory() {
        history.clear()
        saveHistory()
    }

    private fun saveHistory() {
        val arr = JSONArray()
        for (h in history) {
            arr.put(JSONObject().apply { put("title", h.title); put("url", h.url); put("ts", h.timestampMs) })
        }
        File(profileDir(activeProfileId), "history.json").writeText(arr.toString(2))
    }

    fun recordDownload(filename: String, url: String, localPath: String, status: String) {
        downloads.add(0, DownloadRecord(System.currentTimeMillis(), filename, url, localPath, status))
        if (downloads.size > 120) downloads.subList(120, downloads.size).clear()
        val arr = JSONArray()
        for (d in downloads) {
            arr.put(JSONObject().apply {
                put("id", d.id); put("filename", d.filename); put("url", d.url)
                put("localPath", d.localPath); put("status", d.status)
            })
        }
        File(profileDir(activeProfileId), "downloads.json").writeText(arr.toString(2))
    }

    fun incrementBlockedAds(count: Long = 1L) {
        blockedAdsTotal += count
    }

    fun savePassword(origin: String, username: String, password: String) {
        if (!settings.savePasswords || origin.isBlank() || password.isBlank()) return
        passwords.removeAll { it.origin == origin && it.username == username }
        passwords.add(0, SavedPassword(UUID.randomUUID().toString(), origin, username, password))
        saveEncryptedVaults(profileDir(activeProfileId))
    }

    fun deletePassword(id: String) {
        passwords.removeAll { it.id == id }
        saveEncryptedVaults(profileDir(activeProfileId))
    }

    fun saveAddress(fullName: String, street: String, cityStateZip: String, phone: String, email: String) {
        if (!settings.saveAddresses || fullName.isBlank()) return
        addresses.add(0, SavedAddress(UUID.randomUUID().toString(), fullName, street, cityStateZip, phone, email))
        saveEncryptedVaults(profileDir(activeProfileId))
    }

    fun deleteAddress(id: String) {
        addresses.removeAll { it.id == id }
        saveEncryptedVaults(profileDir(activeProfileId))
    }

    // Android Keystore AES/GCM vault encryption matching desktop DPAPI encrypted storage
    private fun getOrCreateKey(): SecretKey? = try {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey("LynxionVaultKey", null) as? SecretKey) ?: run {
            val kg = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
            kg.init(
                KeyGenParameterSpec.Builder("LynxionVaultKey", KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                    .build()
            )
            kg.generateKey()
        }
    } catch (_: Exception) { null }

    private fun encryptVault(plain: String): String {
        val key = getOrCreateKey() ?: return Base64.encodeToString(plain.toByteArray(StandardCharsets.UTF_8), Base64.NO_WRAP)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, key)
        val iv = cipher.iv
        val enc = cipher.doFinal(plain.toByteArray(StandardCharsets.UTF_8))
        val obj = JSONObject()
        obj.put("iv", Base64.encodeToString(iv, Base64.NO_WRAP))
        obj.put("data", Base64.encodeToString(enc, Base64.NO_WRAP))
        return obj.toString()
    }

    private fun decryptVault(stored: String): String {
        if (stored.isBlank()) return ""
        return try {
            if (stored.trimStart().startsWith("{")) {
                val obj = JSONObject(stored)
                val iv = Base64.decode(obj.getString("iv"), Base64.NO_WRAP)
                val enc = Base64.decode(obj.getString("data"), Base64.NO_WRAP)
                val key = getOrCreateKey() ?: return ""
                val cipher = Cipher.getInstance("AES/GCM/NoPadding")
                cipher.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(128, iv))
                String(cipher.doFinal(enc), StandardCharsets.UTF_8)
            } else {
                String(Base64.decode(stored, Base64.NO_WRAP), StandardCharsets.UTF_8)
            }
        } catch (_: Exception) { "" }
    }

    private fun loadEncryptedVaults(dir: File) {
        passwords.clear()
        addresses.clear()
        val pf = File(dir, "passwords.vault")
        if (pf.exists()) {
            try {
                val arr = JSONArray(decryptVault(pf.readText()))
                for (i in 0 until arr.length()) {
                    val o = arr.getJSONObject(i)
                    passwords.add(SavedPassword(o.optString("id"), o.optString("origin"), o.optString("username"), o.optString("password")))
                }
            } catch (_: Exception) {}
        }
        val af = File(dir, "addresses.vault")
        if (af.exists()) {
            try {
                val arr = JSONArray(decryptVault(af.readText()))
                for (i in 0 until arr.length()) {
                    val o = arr.getJSONObject(i)
                    addresses.add(SavedAddress(o.optString("id"), o.optString("fullName"), o.optString("street"), o.optString("cityStateZip"), o.optString("phone"), o.optString("email")))
                }
            } catch (_: Exception) {}
        }
    }

    private fun saveEncryptedVaults(dir: File) {
        val pArr = JSONArray()
        for (p in passwords) {
            pArr.put(JSONObject().apply { put("id", p.id); put("origin", p.origin); put("username", p.username); put("password", p.password) })
        }
        File(dir, "passwords.vault").writeText(encryptVault(pArr.toString()))

        val aArr = JSONArray()
        for (a in addresses) {
            aArr.put(JSONObject().apply {
                put("id", a.id); put("fullName", a.fullName); put("street", a.street)
                put("cityStateZip", a.cityStateZip); put("phone", a.phone); put("email", a.email)
            })
        }
        File(dir, "addresses.vault").writeText(encryptVault(aArr.toString()))
    }

    fun resolveOmniboxInput(rawInput: String): String {
        val raw = rawInput.trim()
        if (raw.isEmpty()) return "lynxion://newtab"
        val low = raw.lowercase()
        if (low.startsWith("lynxion://") || low.startsWith("http://") || low.startsWith("https://") ||
            low.startsWith("about:") || low.startsWith("data:") || low.startsWith("file://")) {
            return if (settings.httpsOnlyMode && low.startsWith("http://")) {
                "https://" + raw.substring(7)
            } else raw
        }
        val looksLikeUrl = !raw.contains(' ') && (raw.contains('.') || raw.startsWith("localhost"))
        if (looksLikeUrl) {
            val scheme = if (settings.httpsOnlyMode || !raw.startsWith("localhost")) "https://" else "http://"
            return scheme + raw
        }
        val q = URLEncoder.encode(raw, "UTF-8")
        return when (settings.searchEngine.lowercase()) {
            "google" -> "https://www.google.com/search?q=$q"
            "bing" -> "https://www.bing.com/search?q=$q"
            "startpage" -> "https://www.startpage.com/do/dsearch?query=$q"
            "brave" -> "https://search.brave.com/search?q=$q"
            "kagi" -> "https://kagi.com/search?q=$q"
            else -> "https://duckduckgo.com/?q=$q"
        }
    }

    fun formatOmniboxLabel(url: String): String {
        val low = url.lowercase()
        return when {
            low.startsWith("lynxion://newtab") || url.isBlank() -> ""
            low.startsWith("lynxion://settings") -> "Settings"
            low.startsWith("lynxion://experiments") -> "Experiments"
            low.startsWith("lynxion://shields") -> "Shields"
            low.startsWith("lynxion://profiles") -> "Profiles"
            low.startsWith("lynxion://bookmarks") -> "Bookmarks"
            low.startsWith("lynxion://history") -> "History"
            low.startsWith("lynxion://downloads") -> "Downloads"
            low.startsWith("lynxion://passwords") -> "Passwords"
            low.startsWith("lynxion://addresses") -> "Addresses"
            low.startsWith("lynxion://extensions") -> "Extensions"
            low.startsWith("lynxion://about") -> "About Lynxion"
            low.startsWith("http://") || low.startsWith("https://") -> {
                val h = Uri.parse(url).host ?: url
                if (h.startsWith("www.")) h.substring(4) else h
            }
            else -> url
        }
    }

    fun omniboxSuggestions(query: String): List<HistoryRecord> {
        val q = query.trim().lowercase()
        if (q.isEmpty()) return emptyList()
        val out = mutableListOf<HistoryRecord>()
        for (b in bookmarks) {
            if (b.title.lowercase().contains(q) || b.url.lowercase().contains(q)) {
                out.add(HistoryRecord("★ ${b.title}", b.url, 0))
                if (out.size >= 5) return out
            }
        }
        for (h in history) {
            if (h.title.lowercase().contains(q) || h.url.lowercase().contains(q)) {
                if (out.none { it.url == h.url }) {
                    out.add(h)
                    if (out.size >= 6) return out
                }
            }
        }
        return out
    }
}
