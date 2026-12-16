package com.nebulynx.lynxion

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.widget.EditText
import android.widget.LinearLayout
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
import androidx.core.app.ActivityOptionsCompat
import androidx.core.view.WindowCompat
import com.kyant.backdrop.backdrops.rememberLayerBackdrop
import com.nebulynx.lynxion.model.BookmarkRecord
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.*

class BookmarksActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_CURRENT_TITLE = "current_title"
        const val EXTRA_CURRENT_URL = "current_url"
    }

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
            BookmarksScreen()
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

    private fun openUrlInBrowser(url: String) {
        val i = Intent(this, MainActivity::class.java).apply {
            action = Intent.ACTION_VIEW
            data = Uri.parse(url)
        }
        val opts = ActivityOptionsCompat.makeCustomAnimation(this, R.anim.page_bg_resume, R.anim.page_exit_down)
        startActivity(i, opts.toBundle())
        finish()
    }

    @Composable
    private fun BookmarksScreen() {
        var rev by remember { mutableIntStateOf(0) }
        var searchQuery by remember { mutableStateOf("") }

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
                            text = "Bookmarks",
                            color = textPrimary,
                            fontFamily = LynxionFont,
                            fontSize = 32.sp,
                            fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(top = 2.dp, bottom = 12.dp)
                        )

                        LynxionSearchField(
                            query = searchQuery,
                            onQueryChange = { searchQuery = it },
                            hint = "Search Bookmarks",
                            backdrop = backdrop,
                            liquidGlass = glass,
                            palette = pal,
                            modifier = Modifier.padding(bottom = 8.dp)
                        )

                        LynxionSectionLabel("ACTIONS", pal)
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 18.dp)
                        ) {
                            LynxionSettingsNavRow(
                                title = "Add Bookmark",
                                subtitle = "Save a page to your active profile",
                                valueLabel = "+",
                                iconRes = R.drawable.ic_set_bookmarks,
                                palette = pal,
                                showDivider = false,
                                onClick = { promptAddBookmark { rev++ } }
                            )
                        }

                        val q = searchQuery.trim().lowercase()
                        val filtered = remember(dummy, q) {
                            storage.bookmarks.filter {
                                q.isEmpty() || it.title.lowercase().contains(q) || it.url.lowercase().contains(q)
                            }
                        }

                        LynxionSectionLabel("SAVED BOOKMARKS (${filtered.size})", pal)
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .lynxionGlassSurface(backdrop, glass, pal, cornerRadius = 18.dp)
                        ) {
                            if (filtered.isEmpty()) {
                                Column(Modifier.padding(16.dp)) {
                                    Text(
                                        text = if (q.isEmpty()) "No bookmarks saved" else "No matching bookmarks",
                                        color = textPrimary,
                                        fontFamily = LynxionFont,
                                        fontSize = 15.sp
                                    )
                                    Text(
                                        text = "Tap ☆ in the browser menu or Add Bookmark above.",
                                        color = textMuted,
                                        fontFamily = LynxionFont,
                                        fontSize = 12.5.sp
                                    )
                                }
                            } else {
                                filtered.forEachIndexed { idx, rec ->
                                    LynxionSettingsNavRow(
                                        title = rec.title,
                                        subtitle = rec.url,
                                        valueLabel = "Open",
                                        iconRes = R.drawable.ic_set_bookmarks,
                                        palette = pal,
                                        showDivider = idx != filtered.lastIndex,
                                        onClick = { openUrlInBrowser(rec.url) },
                                        onLongClick = { showBookmarkOptions(rec) { rev++ } }
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    private fun promptAddBookmark(onUpdated: () -> Unit) {
        val preTitle = intent.getStringExtra(EXTRA_CURRENT_TITLE)?.takeIf { it.isNotBlank() } ?: ""
        val preUrl = intent.getStringExtra(EXTRA_CURRENT_URL)?.takeIf { it.startsWith("http") } ?: ""
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 8) }
        val etT = EditText(this).apply { hint = "Title"; setText(preTitle) }
        val etU = EditText(this).apply { hint = "https://..."; setText(preUrl) }
        box.addView(etT); box.addView(etU)
        AlertDialog.Builder(this)
            .setTitle("New Bookmark")
            .setView(box)
            .setPositiveButton("Save") { _, _ ->
                val u = etU.text.toString().trim()
                val t = etT.text.toString().trim().ifEmpty { u }
                if (u.isNotEmpty()) {
                    storage.removeBookmark(u)
                    storage.toggleBookmark(t, u)
                    onUpdated()
                }
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun showBookmarkOptions(rec: BookmarkRecord, onUpdated: () -> Unit) {
        AlertDialog.Builder(this)
            .setTitle(rec.title)
            .setMessage(rec.url)
            .setPositiveButton("Open") { _, _ -> openUrlInBrowser(rec.url) }
            .setNeutralButton("Copy URL") { _, _ ->
                val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                cm.setPrimaryClip(ClipData.newPlainText("Bookmark URL", rec.url))
                Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton("Delete") { _, _ ->
                storage.removeBookmark(rec.url)
                onUpdated()
            }
            .show()
    }
}
