package com.nebulynx.lynxion.updater

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.nebulynx.lynxion.BuildConfig
import com.nebulynx.lynxion.model.LynxionTheme
import org.json.JSONObject
import rikka.shizuku.Shizuku
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL

data class ReleaseUpdateInfo(
    val checkedOk: Boolean,
    val updateAvailable: Boolean,
    val currentVersion: String,
    val latestTag: String,
    val downloadUrl: String?,
    val assetName: String,
    val releaseNotes: String,
    val message: String
)

object AppUpdater {
    const val SHIZUKU_REQ_CODE = 4202

    fun isInAppUpdaterEnabled(): Boolean = BuildConfig.ENABLE_IN_APP_UPDATER

    private fun parseVersionTuple(ver: String): List<Int> {
        val clean = ver.trim().removePrefix("v").substringBefore('-').substringBefore('+')
        return clean.split('.').map { it.filter(Char::isDigit).toIntOrNull() ?: 0 }.let { parts ->
            listOf(parts.getOrElse(0) { 0 }, parts.getOrElse(1) { 0 }, parts.getOrElse(2) { 0 })
        }
    }

    private fun isNewer(latest: String, current: String): Boolean {
        val a = parseVersionTuple(latest)
        val b = parseVersionTuple(current)
        for (i in 0..2) {
            if (a[i] > b[i]) return true
            if (a[i] < b[i]) return false
        }
        return false
    }

    fun checkLatestRelease(): ReleaseUpdateInfo {
        if (!isInAppUpdaterEnabled()) {
            return ReleaseUpdateInfo(
                checkedOk = true,
                updateAvailable = false,
                currentVersion = BuildConfig.VERSION_NAME,
                latestTag = BuildConfig.VERSION_NAME,
                downloadUrl = null,
                assetName = BuildConfig.APK_RELEASE_ASSET_NAME,
                releaseNotes = "",
                message = "Updates are managed externally via Obtainium."
            )
        }
        return try {
            val conn = (URL(LynxionTheme.GITHUB_RELEASES_API).openConnection() as HttpURLConnection).apply {
                connectTimeout = 6000
                readTimeout = 9000
                setRequestProperty("Accept", "application/vnd.github+json")
                setRequestProperty("User-Agent", "Lynxion-Android/${BuildConfig.VERSION_NAME}")
            }
            val code = conn.responseCode
            if (code == 404) {
                conn.disconnect()
                return ReleaseUpdateInfo(
                    checkedOk = true,
                    updateAvailable = false,
                    currentVersion = BuildConfig.VERSION_NAME,
                    latestTag = "v${BuildConfig.VERSION_NAME}",
                    downloadUrl = null,
                    assetName = BuildConfig.APK_RELEASE_ASSET_NAME,
                    releaseNotes = "",
                    message = "No GitHub releases published yet."
                )
            }
            if (code !in 200..299) {
                conn.disconnect()
                return ReleaseUpdateInfo(false, false, BuildConfig.VERSION_NAME, "", null, BuildConfig.APK_RELEASE_ASSET_NAME, "", "GitHub Releases returned HTTP $code")
            }
            val body = conn.inputStream.bufferedReader().use { it.readText() }
            conn.disconnect()
            val doc = JSONObject(body)
            val tag = doc.optString("tag_name").ifBlank { BuildConfig.VERSION_NAME }
            val notes = doc.optString("body")
            val assets = doc.optJSONArray("assets")
            var chosenUrl: String? = null
            var chosenName = BuildConfig.APK_RELEASE_ASSET_NAME
            if (assets != null) {
                for (i in 0 until assets.length()) {
                    val item = assets.optJSONObject(i) ?: continue
                    val n = item.optString("name")
                    if (n.equals("browser-foss-release.apk", ignoreCase = true) ||
                        n.equals(BuildConfig.APK_RELEASE_ASSET_NAME, ignoreCase = true)) {
                        chosenUrl = item.optString("browser_download_url")
                        chosenName = n
                        break
                    }
                }
                if (chosenUrl == null) {
                    for (i in 0 until assets.length()) {
                        val item = assets.optJSONObject(i) ?: continue
                        val n = item.optString("name")
                        if (n.endsWith(".apk", ignoreCase = true) && !n.contains("obtain", ignoreCase = true)) {
                            chosenUrl = item.optString("browser_download_url")
                            chosenName = n
                            break
                        }
                    }
                }
            }
            val newer = isNewer(tag, BuildConfig.VERSION_NAME)
            ReleaseUpdateInfo(
                checkedOk = true,
                updateAvailable = newer && chosenUrl != null,
                currentVersion = BuildConfig.VERSION_NAME,
                latestTag = tag,
                downloadUrl = chosenUrl,
                assetName = chosenName,
                releaseNotes = notes,
                message = when {
                    newer && chosenUrl != null -> "Update ready: $tag ($chosenName)"
                    newer -> "New release $tag found, waiting for $chosenName"
                    else -> "Lynxion v${BuildConfig.VERSION_NAME} is up to date"
                }
            )
        } catch (e: Exception) {
            ReleaseUpdateInfo(false, false, BuildConfig.VERSION_NAME, "", null, BuildConfig.APK_RELEASE_ASSET_NAME, "", "Offline or unreachable: ${e.message ?: "error"}")
        }
    }

    fun downloadReleaseApk(
        context: Context,
        downloadUrl: String,
        filename: String = "browser-foss-release.apk",
        onProgress: (Float, String) -> Unit
    ): File? {
        return try {
            val dir = File(context.cacheDir, "updates").apply { mkdirs() }
            val dest = File(dir, filename.ifBlank { "browser-foss-release.apk" })
            val tmp = File(dir, "$filename.part")
            val conn = (URL(downloadUrl).openConnection() as HttpURLConnection).apply {
                instanceFollowRedirects = true
                connectTimeout = 10000
                readTimeout = 20000
                setRequestProperty("User-Agent", "Lynxion-Android/${BuildConfig.VERSION_NAME}")
            }
            val total = conn.contentLengthLong
            var readTotal = 0L
            conn.inputStream.use { inp ->
                FileOutputStream(tmp).use { out ->
                    val buf = ByteArray(16 * 1024)
                    while (true) {
                        val n = inp.read(buf)
                        if (n <= 0) break
                        out.write(buf, 0, n)
                        readTotal += n
                        if (total > 0L) {
                            val pct = (readTotal.toFloat() / total.toFloat()).coerceIn(0f, 1f)
                            val mbDone = readTotal / (1024f * 1024f)
                            val mbTot = total / (1024f * 1024f)
                            onProgress(pct, String.format("%.1f / %.1f MB", mbDone, mbTot))
                        } else {
                            onProgress(0.5f, String.format("%.1f MB downloaded", readTotal / (1024f * 1024f)))
                        }
                    }
                }
            }
            conn.disconnect()
            if (dest.exists()) dest.delete()
            tmp.renameTo(dest)
            onProgress(1f, "Ready to install (${dest.name})")
            dest
        } catch (_: Exception) {
            null
        }
    }

    fun installStandard(context: Context, apkFile: File): String? {
        if (!apkFile.exists()) return "Downloaded APK missing"
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && !context.packageManager.canRequestPackageInstalls()) {
            val permIntent = Intent(
                Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                Uri.parse("package:${context.packageName}")
            ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(permIntent)
            return "Grant 'Install unknown apps' permission, then tap Standard Install again"
        }
        val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", apkFile)
        val intent = Intent(Intent.ACTION_VIEW).apply {
            setDataAndType(uri, "application/vnd.android.package-archive")
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        context.startActivity(intent)
        return null
    }

    fun isShizukuAvailable(): Boolean = try {
        Shizuku.pingBinder()
    } catch (_: Throwable) {
        false
    }

    fun installViaShizuku(apkFile: File): Pair<Boolean, String> {
        if (!apkFile.exists()) return false to "Downloaded APK not found"
        if (!isShizukuAvailable()) return false to "Shizuku service is not running"
        return try {
            if (Shizuku.checkSelfPermission() != PackageManager.PERMISSION_GRANTED) {
                Shizuku.requestPermission(SHIZUKU_REQ_CODE)
                return false to "Requested Shizuku permission — approve the prompt and tap Shizuku Install again"
            }
            val method = Shizuku::class.java.getDeclaredMethod(
                "newProcess",
                Array<String>::class.java,
                Array<String>::class.java,
                String::class.java
            ).apply { isAccessible = true }
            val cmd = arrayOf("sh", "-c", "cat '${apkFile.absolutePath}' | pm install -r -S ${apkFile.length()}")
            val proc = method.invoke(null, cmd, null, null) as Process
            val out = proc.inputStream.bufferedReader().use { it.readText() }
            val err = proc.errorStream.bufferedReader().use { it.readText() }
            val code = proc.waitFor()
            if (code == 0 && out.contains("Success", ignoreCase = true)) {
                true to "Installed via Shizuku successfully!"
            } else {
                false to "Shizuku install failed ($code): ${(out + "\n" + err).trim().ifBlank { "unknown error" }}"
            }
        } catch (t: Throwable) {
            false to "Shizuku error: ${t.message ?: t.javaClass.simpleName}"
        }
    }
}
