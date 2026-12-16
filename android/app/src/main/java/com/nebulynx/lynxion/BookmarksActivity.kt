package com.nebulynx.lynxion

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.widget.*
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityOptionsCompat
import androidx.core.content.res.ResourcesCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import com.nebulynx.lynxion.model.BookmarkRecord
import com.nebulynx.lynxion.model.LynxionTheme
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage
import com.nebulynx.lynxion.ui.DeviceLayout
import com.nebulynx.lynxion.ui.LiquidGlass

class BookmarksActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_CURRENT_TITLE = "current_title"
        const val EXTRA_CURRENT_URL = "current_url"
    }

    private lateinit var storage: LynxionStorage
    private lateinit var settingsRoot: LinearLayout
    private lateinit var settingsStatusBarScrim: View
    private lateinit var settingsTopBar: LinearLayout
    private lateinit var btnSettingsBack: TextView
    private lateinit var tvNavTitle: TextView
    private lateinit var btnSettingsDone: TextView
    private lateinit var settingsScroll: ScrollView
    private lateinit var settingsContent: LinearLayout
    private lateinit var tvLargeTitle: TextView
    private lateinit var etSettingsSearch: EditText
    private lateinit var settingsListHost: LinearLayout

    private var searchQuery: String = ""
    private var outfitTypeface: Typeface? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            overrideActivityTransition(OVERRIDE_TRANSITION_CLOSE, R.anim.page_bg_resume, R.anim.page_exit_down)
        }
        setContentView(R.layout.activity_settings)

        storage = LynxionStorage(applicationContext)
        outfitTypeface = ResourcesCompat.getFont(this, R.font.outfit)

        settingsRoot = findViewById(R.id.settingsRoot)
        settingsStatusBarScrim = findViewById(R.id.settingsStatusBarScrim)
        settingsTopBar = findViewById(R.id.settingsTopBar)
        btnSettingsBack = findViewById(R.id.btnSettingsBack)
        tvNavTitle = findViewById(R.id.tvNavTitle)
        btnSettingsDone = findViewById(R.id.btnSettingsDone)
        settingsScroll = findViewById(R.id.settingsScroll)
        settingsContent = findViewById(R.id.settingsContent)
        tvLargeTitle = findViewById(R.id.tvLargeTitle)
        etSettingsSearch = findViewById(R.id.etSettingsSearch)
        settingsListHost = findViewById(R.id.settingsListHost)

        ViewCompat.setOnApplyWindowInsetsListener(settingsRoot) { _, insets ->
            val sys = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            val d = density()
            settingsStatusBarScrim.layoutParams = settingsStatusBarScrim.layoutParams.apply { height = sys.top }
            settingsTopBar.setPadding((12 * d).toInt() + sys.left, (6 * d).toInt(), (14 * d).toInt() + sys.right, (6 * d).toInt())
            settingsScroll.setPadding(sys.left, 0, sys.right, sys.bottom)
            insets
        }
        ViewCompat.requestApplyInsets(settingsRoot)

        btnSettingsBack.visibility = View.GONE
        tvNavTitle.text = ""
        tvLargeTitle.text = "Bookmarks"
        etSettingsSearch.hint = "Search Bookmarks"
        btnSettingsDone.setOnClickListener { finish() }

        etSettingsSearch.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                searchQuery = s?.toString()?.trim()?.lowercase() ?: ""
                render()
            }
            override fun afterTextChanged(s: Editable?) {}
        })

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() { finish() }
        })

        render()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        render()
    }

    override fun finish() {
        super.finish()
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            @Suppress("DEPRECATION")
            overridePendingTransition(R.anim.page_bg_resume, R.anim.page_exit_down)
        }
    }

    private fun density(): Float = resources.displayMetrics.density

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

    @Suppress("DEPRECATION")
    private fun render() {
        val pal = LynxionTheme.palette(isLightTheme(), storage.settings)
        val glass = storage.settings.liquidGlass
        val d = density()
        val baseCanvas = if (pal.light) Color.parseColor("#F2F2F7") else Color.parseColor("#000000")
        val sepCol = if (pal.light) Color.parseColor("#E5E5EA") else Color.parseColor("#38383A")
        val canvasDraw = LiquidGlass.canvasBackgroundDrawable(pal, glass, if (storage.settings.accentTint) pal.bgPrimary else baseCanvas)

        val dev = DeviceLayout.measure(this)
        val sidePad = if (dev.isTabletOrUnfolded) maxOf((16 * d).toInt(), (dev.widthPx - (680 * d).toInt()) / 2) else (16 * d).toInt()
        settingsContent.setPadding(sidePad, 0, sidePad, (36 * d).toInt())

        val sysTopColor = if (pal.light) Color.parseColor("#EEF2FA") else Color.parseColor("#0B0C10")
        window.statusBarColor = if (glass) sysTopColor else baseCanvas
        window.navigationBarColor = if (glass) sysTopColor else baseCanvas
        WindowCompat.getInsetsController(window, settingsRoot).apply {
            isAppearanceLightStatusBars = pal.light
            isAppearanceLightNavigationBars = pal.light
        }

        settingsRoot.background = canvasDraw
        settingsStatusBarScrim.setBackgroundColor(Color.TRANSPARENT)
        settingsTopBar.setBackgroundColor(Color.TRANSPARENT)
        btnSettingsDone.setTextColor(pal.accentColor)
        tvLargeTitle.setTextColor(pal.textPrimary)

        etSettingsSearch.background = LiquidGlass.cardDrawable(pal, glass, 12f, d, elevated = true)
        etSettingsSearch.setTextColor(pal.textPrimary)
        etSettingsSearch.setHintTextColor(pal.textMuted)

        settingsListHost.removeAllViews()

        // 1. Add Bookmark Card
        addSectionLabel("ACTIONS", pal)
        val actCard = makeCard(pal, glass)
        addNavRow(actCard, "Add Bookmark", "Save a new page to your active profile", "+", pal, sepCol, true, R.drawable.ic_set_bookmarks, onClick = {
            promptAddBookmark()
        })
        settingsListHost.addView(actCard)

        // 2. Bookmarks List Card
        val filtered = storage.bookmarks.filter {
            searchQuery.isEmpty() || it.title.lowercase().contains(searchQuery) || it.url.lowercase().contains(searchQuery)
        }
        addSectionLabel("SAVED BOOKMARKS (${filtered.size})", pal)
        val bmCard = makeCard(pal, glass)
        if (filtered.isEmpty()) {
            addInfoRow(bmCard, if (searchQuery.isEmpty()) "No bookmarks saved" else "No matching bookmarks", "Tap ☆ in the browser menu or Add Bookmark above.", pal)
        } else {
            filtered.forEachIndexed { idx, rec ->
                addNavRow(
                    bmCard,
                    rec.title,
                    rec.url,
                    "Open",
                    pal,
                    sepCol,
                    idx == filtered.lastIndex,
                    R.drawable.ic_set_bookmarks,
                    onClick = { openUrlInBrowser(rec.url) },
                    onLongClick = { showBookmarkOptions(rec) }
                )
            }
        }
        settingsListHost.addView(bmCard)
    }

    private fun promptAddBookmark() {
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
                    render()
                }
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun showBookmarkOptions(rec: BookmarkRecord) {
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
                render()
            }
            .show()
    }

    private fun addSectionLabel(text: String, pal: ThemePalette) {
        val d = density()
        settingsListHost.addView(TextView(this).apply {
            this.text = text
            textSize = 12f
            typeface = outfitTypeface
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(pal.textMuted)
            letterSpacing = 0.06f
            setPadding((14 * d).toInt(), (16 * d).toInt(), 0, (6 * d).toInt())
        })
    }

    private fun makeCard(pal: ThemePalette, glass: Boolean): LinearLayout = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        background = LiquidGlass.cardDrawable(pal, glass, 16f, density(), elevated = false)
        layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT)
    }

    private fun addDivider(card: LinearLayout, sepCol: Int) {
        val d = density()
        card.addView(View(this).apply {
            setBackgroundColor(sepCol)
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (0.7f * d).toInt().coerceAtLeast(1)).apply {
                marginStart = (49 * d).toInt()
            }
        })
    }

    private fun addNavRow(
        card: LinearLayout,
        title: String,
        subtitle: String?,
        valueLabel: String,
        pal: ThemePalette,
        sepCol: Int,
        isLast: Boolean,
        iconRes: Int,
        onClick: () -> Unit,
        onLongClick: (() -> Unit)? = null
    ) {
        val d = density()
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding((16 * d).toInt(), (13 * d).toInt(), (14 * d).toInt(), (13 * d).toInt())
            isClickable = true
            isFocusable = true
            setOnClickListener { onClick() }
            if (onLongClick != null) setOnLongClickListener { onLongClick(); true }
        }
        row.addView(ImageView(this).apply {
            setImageResource(iconRes)
            setColorFilter(pal.textPrimary)
            alpha = 0.85f
            background = null
            layoutParams = LinearLayout.LayoutParams((20 * d).toInt(), (20 * d).toInt()).apply { marginEnd = (13 * d).toInt() }
        })
        val textCol = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
        }
        textCol.addView(TextView(this).apply { text = title; textSize = 15.5f; typeface = outfitTypeface; setTextColor(pal.textPrimary); maxLines = 1 })
        if (!subtitle.isNullOrBlank()) {
            textCol.addView(TextView(this).apply { text = subtitle; textSize = 12f; typeface = outfitTypeface; setTextColor(pal.textMuted); maxLines = 1 })
        }
        row.addView(textCol)
        if (valueLabel.isNotBlank()) {
            row.addView(TextView(this).apply { text = valueLabel; textSize = 13.5f; typeface = outfitTypeface; setTextColor(pal.textMuted) })
        }
        row.addView(TextView(this).apply { text = "›"; textSize = 20f; setTextColor(pal.textMuted); setPadding((6 * d).toInt(), 0, 0, 0) })
        card.addView(row)
        if (!isLast) addDivider(card, sepCol)
    }

    private fun addInfoRow(card: LinearLayout, title: String, subtitle: String, pal: ThemePalette) {
        val d = density()
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding((16 * d).toInt(), (14 * d).toInt(), (16 * d).toInt(), (14 * d).toInt())
        }
        col.addView(TextView(this).apply { text = title; textSize = 15f; typeface = outfitTypeface; setTextColor(pal.textPrimary) })
        col.addView(TextView(this).apply { text = subtitle; textSize = 12.5f; typeface = outfitTypeface; setTextColor(pal.textMuted) })
        card.addView(col)
    }
}
