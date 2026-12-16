package com.nebulynx.lynxion.ui

import android.app.Dialog
import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.media.MediaPlayer
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.materialswitch.MaterialSwitch
import com.nebulynx.lynxion.R
import com.nebulynx.lynxion.model.HistoryRecord
import com.nebulynx.lynxion.model.TabRecord
import com.nebulynx.lynxion.model.ThemePalette
import com.nebulynx.lynxion.storage.LynxionStorage

class SuggestionsAdapter(
    private val items: MutableList<HistoryRecord>,
    private var palette: ThemePalette,
    private val onPick: (HistoryRecord) -> Unit
) : RecyclerView.Adapter<SuggestionsAdapter.VH>() {

    class VH(v: View) : RecyclerView.ViewHolder(v) {
        val title: TextView = v.findViewById(R.id.sugTitle)
        val url: TextView = v.findViewById(R.id.sugUrl)
    }

    fun update(newItems: List<HistoryRecord>, pal: ThemePalette) {
        palette = pal
        items.clear()
        items.addAll(newItems)
        notifyDataSetChanged()
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): VH {
        val v = LayoutInflater.from(parent.context).inflate(R.layout.item_suggestion, parent, false)
        return VH(v)
    }

    override fun getItemCount(): Int = items.size

    override fun onBindViewHolder(h: VH, position: Int) {
        val rec = items[position]
        h.title.text = rec.title
        h.title.setTextColor(palette.textPrimary)
        h.url.text = rec.url
        h.url.setTextColor(palette.textMuted)
        h.itemView.setOnClickListener { onPick(rec) }
    }
}

object PopupsAndSheets {

    fun showShieldsPopup(
        context: Context,
        palette: ThemePalette,
        host: String,
        tabBlocked: Int,
        storage: LynxionStorage,
        onChanged: () -> Unit,
        onReloadActive: () -> Unit,
        onOpenFullShields: () -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (18 * density).toInt()
        val glassBg = if (palette.light) Color.argb(242, 255, 255, 255) else Color.argb(238, 26, 26, 30)
        val borderCol = if (palette.light) Color.argb(45, 0, 0, 0) else Color.argb(45, 255, 255, 255)

        val cleanHost = host.trim().lowercase()
        val isSiteHost = cleanHost.isNotEmpty() && cleanHost != "lynxion"
        val sitePaused = isSiteHost && storage.isHostShieldsPaused(cleanHost)
        val activeUp = storage.settings.adblockEnabled && storage.settings.adblockLevel != "off" && !sitePaused

        val card = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                cornerRadius = 24f * density
                setColor(glassBg)
                setStroke((1 * density).toInt(), borderCol)
            }
        }

        val statusTv = TextView(context).apply {
            text = if (activeUp) "Shields are UP · ${host.ifBlank { "Global" }}" else "Shields PAUSED · ${host.ifBlank { "Global" }}"
            textSize = 15.5f
            setTextColor(if (activeUp) Color.parseColor("#22C55E") else palette.textMuted)
            setTypeface(typeface, Typeface.BOLD)
        }
        val stats = TextView(context).apply {
            text = "Blocked on tab: $tabBlocked · Total blocked: ${storage.blockedAdsTotal}"
            textSize = 12.5f
            setTextColor(palette.textMuted)
            setPadding(0, (4 * density).toInt(), 0, (12 * density).toInt())
        }
        card.addView(statusTv)
        card.addView(stats)

        fun addToggle(label: String, checked: Boolean, onToggle: (Boolean) -> Unit) {
            val row = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                setPadding(0, (6 * density).toInt(), 0, (6 * density).toInt())
            }
            val tv = TextView(context).apply {
                text = label
                textSize = 14f
                setTextColor(palette.textPrimary)
                layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
            }
            val sw = MaterialSwitch(context).apply {
                isChecked = checked
                setOnCheckedChangeListener { _, b -> onToggle(b); onChanged() }
            }
            row.addView(tv)
            row.addView(sw)
            card.addView(row)
        }

        if (isSiteHost) {
            addToggle("Enable Shields on $cleanHost", !sitePaused) { enabledOnSite ->
                storage.setHostShieldsPaused(cleanHost, !enabledOnSite)
            }
        }
        addToggle("Global Adblock & Trackers", storage.settings.adblockEnabled) {
            storage.settings.adblockEnabled = it
            storage.saveSettings()
        }
        addToggle("Aggressive Blocking (uBO Strict)", storage.settings.adblockLevel == "aggressive") {
            storage.settings.adblockLevel = if (it) "aggressive" else "standard"
            storage.saveSettings()
        }
        addToggle("Resist Fingerprinting (LibreWolf)", storage.settings.resistFingerprinting) {
            storage.settings.resistFingerprinting = it
            storage.saveSettings()
        }

        val btnRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                topMargin = (10 * density).toInt()
            }
        }
        val reloadBtn = TextView(context).apply {
            text = "Reload"
            textSize = 13.5f
            gravity = Gravity.CENTER
            setTextColor(palette.textPrimary)
            setPadding((16 * density).toInt(), (11 * density).toInt(), (16 * density).toInt(), (11 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 999f
                setColor(palette.surfaceElevated)
            }
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                marginEnd = (8 * density).toInt()
            }
            setOnClickListener { d.dismiss(); onReloadActive() }
        }
        val openBtn = TextView(context).apply {
            text = "Shields Settings →"
            textSize = 13.5f
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setPadding(0, (11 * density).toInt(), 0, (11 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 999f
                setColor(palette.accentColor)
            }
            layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
            setOnClickListener { d.dismiss(); onOpenFullShields() }
        }
        btnRow.addView(reloadBtn)
        btnRow.addView(openBtn)
        card.addView(btnRow)

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setWindowAnimations(R.style.LynxionSheetAnim)
            setGravity(Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
            attributes = attributes.apply {
                width = (context.resources.displayMetrics.widthPixels * 0.92).toInt()
                y = (90 * density).toInt()
            }
        }
        d.show()
    }

    fun showHamburgerMenu(
        context: Context,
        palette: ThemePalette,
        tab: TabRecord,
        storage: LynxionStorage,
        isBookmarked: Boolean,
        onAction: (String) -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (14 * density).toInt()
        val glassBg = if (palette.light) Color.argb(242, 255, 255, 255) else Color.argb(240, 26, 26, 30)
        val borderCol = if (palette.light) Color.argb(45, 0, 0, 0) else Color.argb(45, 255, 255, 255)

        val card = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                cornerRadius = 24f * density
                setColor(glassBg)
                setStroke((1 * density).toInt(), borderCol)
            }
        }

        // Top quick-action pill bar (Back, Forward, Reload, Bookmark, New Tab)
        val quickRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, 0, 0, (8 * density).toInt())
        }
        fun addQuickBtn(symbol: String, enabled: Boolean, cmd: String) {
            val tv = TextView(context).apply {
                text = symbol
                textSize = 17f
                gravity = Gravity.CENTER
                alpha = if (enabled) 1f else 0.35f
                setTextColor(palette.textPrimary)
                background = GradientDrawable().apply {
                    cornerRadius = 999f
                    setColor(palette.surfaceElevated)
                }
                layoutParams = LinearLayout.LayoutParams(0, (38 * density).toInt(), 1f).apply {
                    marginStart = (3 * density).toInt()
                    marginEnd = (3 * density).toInt()
                }
                if (enabled) setOnClickListener { d.dismiss(); onAction(cmd) }
            }
            quickRow.addView(tv)
        }
        addQuickBtn("←", tab.canGoBack, "back")
        addQuickBtn("→", tab.canGoForward, "forward")
        addQuickBtn("↻", true, "reload")
        addQuickBtn(if (isBookmarked) "★" else "☆", true, "bookmark")
        addQuickBtn("+", true, "newTab")
        card.addView(quickRow)

        val scroll = ScrollView(context).apply {
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            )
        }
        val list = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }

        fun addItem(title: String, badge: String? = null, cmd: String) {
            val row = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                setPadding((10 * density).toInt(), (9.5f * density).toInt(), (10 * density).toInt(), (9.5f * density).toInt())
                setOnClickListener { d.dismiss(); onAction(cmd) }
            }
            val tv = TextView(context).apply {
                text = title
                textSize = 14.5f
                setTextColor(palette.textPrimary)
                layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
            }
            row.addView(tv)
            if (badge != null) {
                val bv = TextView(context).apply {
                    text = badge
                    textSize = 11.5f
                    setTextColor(palette.accentColor)
                }
                row.addView(bv)
            }
            list.addView(row)
        }

        addItem("New Private Tab", "Incognito", "newPrivateTab")
        if (storage.settings.extraCommandPalette) addItem("Command Palette", "Search All", "commandPalette")
        if (storage.settings.readerViewExperiment) addItem("Reader View", null, "readerView")
        if (storage.settings.mediaPlayerEnabled) addItem("Media Player", null, "mediaPlayer")
        if (storage.settings.mediaDownloader) addItem("Media Downloader", null, "mediaDownloader")
        addItem("Find in Page", null, "findInPage")
        addItem("Desktop Site", if (tab.desktopMode) "ON" else "OFF", "toggleDesktop")
        addItem("Share Page", null, "share")
        addItem("Bookmarks", "${storage.bookmarks.size}", "url:lynxion://bookmarks")
        addItem("History", "${storage.history.size}", "url:lynxion://history")
        addItem("Downloads", "${storage.downloads.size}", "url:lynxion://downloads")
        addItem("Settings", null, "settings")

        scroll.addView(list)
        card.addView(scroll)

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setWindowAnimations(R.style.LynxionSheetAnim)
            setGravity(Gravity.BOTTOM or Gravity.END)
            attributes = attributes.apply {
                width = (296 * density).toInt()
                x = (12 * density).toInt()
                y = (90 * density).toInt()
                flags = flags or WindowManager.LayoutParams.FLAG_DIM_BEHIND
                dimAmount = 0.35f
            }
        }
        d.show()
    }

    fun showCommandPalette(
        context: Context,
        palette: ThemePalette,
        tabs: List<TabRecord>,
        storage: LynxionStorage,
        onSelectTab: (Long) -> Unit,
        onNavigate: (String) -> Unit,
        onCommand: (String) -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (16 * density).toInt()
        val glassBg = if (palette.light) Color.argb(246, 255, 255, 255) else Color.argb(244, 24, 24, 28)

        data class CmdItem(val title: String, val sub: String, val badge: String, val run: () -> Unit)

        val entries = mutableListOf<CmdItem>()
        tabs.forEach { t ->
            entries.add(CmdItem("Switch Tab: ${t.title}", t.url, if (t.isPrivate) "Private" else "Tab") { onSelectTab(t.id) })
        }
        entries.add(CmdItem("Action: New Tab", "Open lynxion://newtab", "Action") { onCommand("newTab") })
        entries.add(CmdItem("Action: New Private Tab", "Open encrypted incognito session", "Action") { onCommand("newPrivateTab") })
        entries.add(CmdItem("Action: Toggle Desktop Site", "Switch user-agent layout", "Action") { onCommand("toggleDesktop") })
        entries.add(CmdItem("Action: Toggle Reader View", "Clean article typography overlay", "Action") { onCommand("readerView") })
        entries.add(CmdItem("Action: Open Media Player", "Control page audio/video or stream", "Action") { onCommand("mediaPlayer") })
        entries.add(CmdItem("Page: Settings", "lynxion://settings", "Internal") { onCommand("settings") })
        entries.add(CmdItem("Page: Shields & Adblock", "lynxion://shields", "Internal") { onNavigate("lynxion://shields") })
        entries.add(CmdItem("Page: Experiments", "lynxion://experiments", "Internal") { onNavigate("lynxion://experiments") })
        entries.add(CmdItem("Page: Bookmarks", "lynxion://bookmarks", "Internal") { onNavigate("lynxion://bookmarks") })
        entries.add(CmdItem("Page: History", "lynxion://history", "Internal") { onNavigate("lynxion://history") })
        entries.add(CmdItem("Page: Downloads", "lynxion://downloads", "Internal") { onNavigate("lynxion://downloads") })
        storage.bookmarks.take(15).forEach { b ->
            entries.add(CmdItem("★ ${b.title}", b.url, "Bookmark") { onNavigate(b.url) })
        }
        storage.history.take(15).forEach { h ->
            if (entries.none { it.sub == h.url }) {
                entries.add(CmdItem(h.title, h.url, "History") { onNavigate(h.url) })
            }
        }

        val root = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                cornerRadius = 24f * density
                setColor(glassBg)
                setStroke((1 * density).toInt(), palette.border)
            }
        }

        val search = EditText(context).apply {
            hint = "Command Palette: tabs, commands, URL..."
            setHintTextColor(palette.textMuted)
            setTextColor(palette.textPrimary)
            textSize = 15f
            isSingleLine = true
            setPadding((14 * density).toInt(), (10 * density).toInt(), (14 * density).toInt(), (10 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 14f * density
                setColor(palette.surfaceElevated)
            }
        }
        root.addView(search)

        val scroll = ScrollView(context).apply {
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (300 * density).toInt()).apply {
                topMargin = (10 * density).toInt()
            }
        }
        val listHost = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
        scroll.addView(listHost)
        root.addView(scroll)

        fun rebuild(q: String) {
            listHost.removeAllViews()
            val ql = q.trim().lowercase()
            val filtered = entries.filter {
                ql.isEmpty() || it.title.lowercase().contains(ql) || it.sub.lowercase().contains(ql)
            }.take(24)

            if (filtered.isEmpty() && ql.isNotEmpty()) {
                val row = TextView(context).apply {
                    text = "Go / Search \"$q\""
                    setTextColor(palette.accentColor)
                    textSize = 14.5f
                    setPadding((10 * density).toInt(), (12 * density).toInt(), (10 * density).toInt(), (12 * density).toInt())
                    setOnClickListener { d.dismiss(); onNavigate(storage.resolveOmniboxInput(q)) }
                }
                listHost.addView(row)
                return
            }

            filtered.forEach { item ->
                val row = LinearLayout(context).apply {
                    orientation = LinearLayout.HORIZONTAL
                    gravity = Gravity.CENTER_VERTICAL
                    setPadding((10 * density).toInt(), (9 * density).toInt(), (10 * density).toInt(), (9 * density).toInt())
                    setOnClickListener { d.dismiss(); item.run() }
                }
                val col = LinearLayout(context).apply {
                    orientation = LinearLayout.VERTICAL
                    layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
                }
                col.addView(TextView(context).apply {
                    text = item.title
                    textSize = 14f
                    setTextColor(palette.textPrimary)
                    maxLines = 1
                })
                col.addView(TextView(context).apply {
                    text = item.sub
                    textSize = 11.5f
                    setTextColor(palette.textMuted)
                    maxLines = 1
                })
                row.addView(col)
                row.addView(TextView(context).apply {
                    text = item.badge
                    textSize = 11f
                    setTextColor(palette.accentColor)
                })
                listHost.addView(row)
            }
        }

        rebuild("")
        search.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                rebuild(s?.toString() ?: "")
            }
            override fun afterTextChanged(s: Editable?) {}
        })

        d.setContentView(root)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setWindowAnimations(R.style.LynxionSheetAnim)
            setGravity(Gravity.CENTER)
            attributes = attributes.apply {
                width = (context.resources.displayMetrics.widthPixels * 0.92).toInt()
                flags = flags or WindowManager.LayoutParams.FLAG_DIM_BEHIND
                dimAmount = 0.45f
            }
        }
        d.show()
    }

    fun showMediaPlayerPopup(
        context: Context,
        palette: ThemePalette,
        pageTitle: String,
        onPageMediaCmd: (String) -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (18 * density).toInt()
        val glassBg = if (palette.light) Color.argb(244, 255, 255, 255) else Color.argb(242, 26, 26, 30)

        var streamPlayer: MediaPlayer? = null
        d.setOnDismissListener {
            try { streamPlayer?.release() } catch (_: Exception) {}
        }

        val card = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                cornerRadius = 24f * density
                setColor(glassBg)
                setStroke((1 * density).toInt(), palette.border)
            }
        }

        val titleTv = TextView(context).apply {
            text = pageTitle.ifBlank { "Lynxion Media Player" }
            textSize = 16f
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(palette.textPrimary)
            maxLines = 1
        }
        val subTv = TextView(context).apply {
            text = "Controls active tab <video>/<audio> or plays a stream URL"
            textSize = 12f
            setTextColor(palette.textMuted)
            setPadding(0, (4 * density).toInt(), 0, (12 * density).toInt())
        }
        card.addView(titleTv)
        card.addView(subTv)

        val ctrlRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER
            setPadding(0, (4 * density).toInt(), 0, (14 * density).toInt())
        }
        fun addMediaBtn(label: String, primary: Boolean = false, onClick: () -> Unit) {
            ctrlRow.addView(TextView(context).apply {
                text = label
                textSize = 14f
                gravity = Gravity.CENTER
                setTextColor(if (primary) Color.WHITE else palette.textPrimary)
                background = GradientDrawable().apply {
                    cornerRadius = 999f
                    setColor(if (primary) palette.accentColor else palette.surfaceElevated)
                }
                layoutParams = LinearLayout.LayoutParams(
                    if (primary) (68 * density).toInt() else (54 * density).toInt(),
                    (42 * density).toInt()
                ).apply {
                    marginStart = (5 * density).toInt()
                    marginEnd = (5 * density).toInt()
                }
                setOnClickListener { onClick() }
            })
        }
        addMediaBtn("-10s") { onPageMediaCmd("seekBack") }
        addMediaBtn("Play", primary = true) {
            val sp = streamPlayer
            if (sp != null) {
                if (sp.isPlaying) sp.pause() else sp.start()
            } else {
                onPageMediaCmd("toggle")
            }
        }
        addMediaBtn("+10s") { onPageMediaCmd("seekFwd") }
        addMediaBtn("Mute") { onPageMediaCmd("mute") }
        card.addView(ctrlRow)

        val urlInput = EditText(context).apply {
            hint = "Optional stream URL (https://.../audio.mp3)"
            setTextColor(palette.textPrimary)
            setHintTextColor(palette.textMuted)
            textSize = 13f
            isSingleLine = true
            setPadding((12 * density).toInt(), (9 * density).toInt(), (12 * density).toInt(), (9 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 12f * density
                setColor(palette.surfaceElevated)
            }
        }
        val playStreamBtn = TextView(context).apply {
            text = "Play Stream URL"
            textSize = 13.5f
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setPadding(0, (10 * density).toInt(), 0, (10 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 999f
                setColor(palette.accentColor)
            }
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                topMargin = (8 * density).toInt()
            }
            setOnClickListener {
                val u = urlInput.text.toString().trim()
                if (u.isEmpty()) return@setOnClickListener
                try {
                    streamPlayer?.release()
                    streamPlayer = MediaPlayer().apply {
                        setDataSource(u)
                        setOnPreparedListener { start() }
                        prepareAsync()
                    }
                    titleTv.text = u.substringAfterLast('/').ifBlank { "Live Stream" }
                    subTv.text = u
                } catch (_: Exception) {
                    Toast.makeText(context, "Unable to play stream URL", Toast.LENGTH_SHORT).show()
                }
            }
        }
        card.addView(urlInput)
        card.addView(playStreamBtn)

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setWindowAnimations(R.style.LynxionSheetAnim)
            setGravity(Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
            attributes = attributes.apply {
                width = (context.resources.displayMetrics.widthPixels * 0.92).toInt()
                y = (90 * density).toInt()
            }
        }
        d.show()
    }

    fun showMediaDownloaderSheet(
        context: Context,
        palette: ThemePalette,
        currentPageUrl: String,
        onDownloadUrl: (String) -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (18 * density).toInt()
        val glassBg = if (palette.light) Color.argb(244, 255, 255, 255) else Color.argb(242, 26, 26, 30)

        val card = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            background = GradientDrawable().apply {
                cornerRadius = 24f * density
                setColor(glassBg)
                setStroke((1 * density).toInt(), palette.border)
            }
        }

        card.addView(TextView(context).apply {
            text = "Lynxion Media Downloader"
            textSize = 16f
            setTypeface(typeface, Typeface.BOLD)
            setTextColor(palette.textPrimary)
        })
        card.addView(TextView(context).apply {
            text = "Paste a direct video, audio, or media URL to save via Download Manager"
            textSize = 12f
            setTextColor(palette.textMuted)
            setPadding(0, (4 * density).toInt(), 0, (12 * density).toInt())
        })

        val et = EditText(context).apply {
            setText(if (currentPageUrl.startsWith("http")) currentPageUrl else "")
            hint = "https://..."
            setTextColor(palette.textPrimary)
            setHintTextColor(palette.textMuted)
            textSize = 13.5f
            isSingleLine = true
            setPadding((12 * density).toInt(), (10 * density).toInt(), (12 * density).toInt(), (10 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 12f * density
                setColor(palette.surfaceElevated)
            }
        }
        val btn = TextView(context).apply {
            text = "Download Media"
            textSize = 14f
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setPadding(0, (11 * density).toInt(), 0, (11 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 999f
                setColor(palette.accentColor)
            }
            layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                topMargin = (10 * density).toInt()
            }
            setOnClickListener {
                val u = et.text.toString().trim()
                if (u.startsWith("http")) {
                    d.dismiss()
                    onDownloadUrl(u)
                } else {
                    Toast.makeText(context, "Enter an http/https media URL", Toast.LENGTH_SHORT).show()
                }
            }
        }
        card.addView(et)
        card.addView(btn)

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setWindowAnimations(R.style.LynxionSheetAnim)
            setGravity(Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
            attributes = attributes.apply {
                width = (context.resources.displayMetrics.widthPixels * 0.92).toInt()
                y = (90 * density).toInt()
            }
        }
        d.show()
    }
}
