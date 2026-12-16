package com.nebulynx.lynxion

import android.app.AlertDialog
import android.app.DownloadManager
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.widget.EditText
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat
import com.kyant.backdrop.backdrops.rememberLayerBackdrop
import com.nebulynx.lynxion.model.DownloadRecord
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.*

class DownloadsActivity : AppCompatActivity() {

    private lateinit var storage: LynxionStorage

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            overrideActivityTransition(OVERRIDE_TRANSITION_CLOSE, R.anim.page_bg_resume, R.anim.page_exit_down)
        }
        storage = LynxionStorage(applicationContext)

        setContent {
            BackHandler { finish() }
            DownloadsScreen()
        }
    }

    override fun finish() {
        super.finish()
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            @Suppress("DEPRECATION")
            overridePendingTransition(R.anim.page_bg_resume, R.anim.page_exit_down)
        }
    }

    private fun isLightTheme(): Boolean = when (storage.settings.themeMode.lowercase()) {
        "light" -> true
        "dark" -> false
        else -> (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) != Configuration.UI_MODE_NIGHT_YES
    }

    @Suppress("DEPRECATION")
    @Composable
    private fun DownloadsScreen() {
        var rev by remember { mutableIntStateOf(0) }
        var searchQuery by remember { mutableStateOf("") }
        var askWhereToSave by remember { mutableStateOf(storage.settings.askWhereToSave) }

        // Read rev so mutations recompose
        val dummy = rev
        val pal = LynxionTheme.palette(isLightTheme(), storage.settings, this)
        val glass = storage.settings.liquidGlass
        val accent = Color(pal.accentColor)
        val textPrimary = Color(pal.textPrimary)
        val textMuted = Color(pal.textMuted)
        val backdrop = rememberLayerBackdrop()

        LaunchedEffect(pal.light) {
            WindowCompat.getInsetsController(window, window.decorView).apply {
                isAppearanceLightStatusBars = pal.light
                isAppearanceLightNavigationBars = pal.light
            }
        }

        val config = LocalConfiguration.current
        val isWide = config.screenWidthDp >= 600

        LynxionAmbientBackdropCanvas(
            backdrop = backdrop,
            palette = pal,
            liquidGlass = glass,
            accentTint = storage.settings.accentTint
        ) {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .statusBarsPadding()
                    .displayCutoutPadding()
                    .navigationBarsPadding()
                    .imePadding()
            ) {
                // Top Settings-style Navigation Bar strictly below status bar
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Spacer(Modifier.weight(1f))
                    LynxionLiquidPillButton(
                        onClick = { finish() },
                        backdrop = backdrop,
                        liquidGlass = glass,
                        palette = pal
                    ) {
                        Text("Done", color = accent, fontFamily = LynxionFont, fontSize = 15.5.sp, fontWeight = FontWeight.Bold)
                    }
                }

                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                    contentAlignment = Alignment.TopCenter
                ) {
                    Column(
                        modifier = Modifier
                            .then(if (isWide) Modifier.widthIn(max = 680.dp) else Modifier.fillMaxWidth())
                            .verticalScroll(rememberScrollState())
                            .padding(horizontal = 16.dp)
                            .padding(bottom = 32.dp)
                    ) {
                        Text(
                            text = "Downloads",
                            color = textPrimary,
                            fontFamily = LynxionFont,
                            fontSize = 32.sp,
                            fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(top = 2.dp, bottom = 12.dp)
                        )

                        LynxionSearchField(
                            query = searchQuery,
                            onQueryChange = { searchQuery = it },
                            hint = "Search Downloads",
                            backdrop = backdrop,
                            liquidGlass = glass,
                            palette = pal,
                            modifier = Modifier.padding(bottom = 8.dp)
                        )

                        LynxionSectionLabel("DOWNLOAD CONTROLS", pal)
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 18.dp)
                        ) {
                            LynxionSettingsNavRow(
                                title = "New URL Download",
                                subtitle = "Download file directly via DownloadManager",
                                valueLabel = "+",
                                iconRes = R.drawable.ic_set_downloads,
                                palette = pal,
                                showDivider = true,
                                onClick = { promptNewDownload { rev++ } }
                            )
                            LynxionSettingsNavRow(
                                title = "Open Android Downloads Folder",
                                subtitle = "View system Downloads app",
                                valueLabel = "Open",
                                iconRes = R.drawable.ic_set_downloads,
                                palette = pal,
                                showDivider = true,
                                onClick = {
                                    try { startActivity(Intent(DownloadManager.ACTION_VIEW_DOWNLOADS)) }
                                    catch (_: Exception) { Toast.makeText(this@DownloadsActivity, "Could not open Downloads app", Toast.LENGTH_SHORT).show() }
                                }
                            )
                            LynxionSettingsToggleRow(
                                title = "Ask Where to Save Files",
                                subtitle = "Confirm filename before enqueueing downloads",
                                checked = askWhereToSave,
                                onCheckedChange = {
                                    askWhereToSave = it
                                    storage.settings.askWhereToSave = it
                                    storage.saveSettings()
                                },
                                backdrop = backdrop,
                                liquidGlass = glass,
                                palette = pal,
                                showDivider = true
                            )
                            LynxionSettingsNavRow(
                                title = "Clear Download History",
                                subtitle = "Erase list from Lynxion profile",
                                valueLabel = "Clear",
                                iconRes = R.drawable.ic_set_reset,
                                palette = pal,
                                showDivider = false,
                                onClick = {
                                    storage.clearDownloads()
                                    rev++
                                }
                            )
                        }

                        val q = searchQuery.trim().lowercase()
                        val filtered = remember(dummy, q) {
                            storage.downloads.filter {
                                q.isEmpty() || it.filename.lowercase().contains(q) || it.url.lowercase().contains(q)
                            }
                        }

                        LynxionSectionLabel("DOWNLOADED FILES (${filtered.size})", pal)
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 18.dp)
                        ) {
                            if (filtered.isEmpty()) {
                                Column(Modifier.padding(16.dp)) {
                                    Text(
                                        text = if (q.isEmpty()) "No downloads yet" else "No matching downloads",
                                        color = textPrimary,
                                        fontFamily = LynxionFont,
                                        fontSize = 15.sp
                                    )
                                    Text(
                                        text = "Downloaded files appear here automatically.",
                                        color = textMuted,
                                        fontFamily = LynxionFont,
                                        fontSize = 12.5.sp
                                    )
                                }
                            } else {
                                filtered.forEachIndexed { idx, rec ->
                                    LynxionSettingsNavRow(
                                        title = rec.filename,
                                        subtitle = rec.url,
                                        valueLabel = rec.status,
                                        iconRes = R.drawable.ic_set_downloads,
                                        palette = pal,
                                        showDivider = idx != filtered.lastIndex,
                                        onClick = { showDownloadActions(rec) }
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    private fun promptNewDownload(onUpdated: () -> Unit) {
        val et = EditText(this).apply { hint = "https://example.com/file.zip" }
        AlertDialog.Builder(this)
            .setTitle("Download File")
            .setView(et)
            .setPositiveButton("Download") { _, _ ->
                val url = et.text.toString().trim()
                if (url.startsWith("http://") || url.startsWith("https://")) {
                    try {
                        val dm = getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
                        val fn = Uri.parse(url).lastPathSegment?.takeIf { it.isNotBlank() } ?: "download.bin"
                        val req = DownloadManager.Request(Uri.parse(url))
                            .setTitle(fn)
                            .setDescription("Downloading with Lynxion")
                            .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                            .setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS, fn)
                        dm.enqueue(req)
                        storage.recordDownload(fn, url, fn, "started")
                        onUpdated()
                    } catch (_: Exception) {
                        Toast.makeText(this, "Download failed to start", Toast.LENGTH_SHORT).show()
                    }
                } else {
                    Toast.makeText(this, "Enter an http/https URL", Toast.LENGTH_SHORT).show()
                }
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun showDownloadActions(rec: DownloadRecord) {
        AlertDialog.Builder(this)
            .setTitle(rec.filename)
            .setMessage("Status: ${rec.status}\nURL: ${rec.url}")
            .setPositiveButton("Open Downloads App") { _, _ ->
                try { startActivity(Intent(DownloadManager.ACTION_VIEW_DOWNLOADS)) } catch (_: Exception) {}
            }
            .setNeutralButton("Copy Link") { _, _ ->
                val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                cm.setPrimaryClip(ClipData.newPlainText("Download URL", rec.url))
                Toast.makeText(this, "URL copied", Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton("Close", null)
            .show()
    }
}
