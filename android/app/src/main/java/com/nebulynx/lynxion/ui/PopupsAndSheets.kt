package com.nebulynx.lynxion.ui

import android.app.Dialog
import android.content.Context
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.LinearLayout
import android.widget.TextView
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
        onOpenFullShields: () -> Unit
    ) {
        val d = Dialog(context)
        val density = context.resources.displayMetrics.density
        val pad = (18 * density).toInt()
        val glassBg = if (palette.light) Color.argb(240, 255, 255, 255) else Color.argb(238, 26, 26, 30)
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

        val header = TextView(context).apply {
            text = "Lynxion Shields · ${host.ifBlank { "Internal" }}"
            textSize = 16f
            setTextColor(palette.textPrimary)
            setTypeface(typeface, android.graphics.Typeface.BOLD)
        }
        val stats = TextView(context).apply {
            text = "Blocked on tab: $tabBlocked · Total blocked: ${storage.blockedAdsTotal}"
            textSize = 12.5f
            setTextColor(palette.textMuted)
            setPadding(0, (4 * density).toInt(), 0, (12 * density).toInt())
        }
        card.addView(header)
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

        addToggle("Shields Adblock Enabled", storage.settings.adblockEnabled) {
            storage.settings.adblockEnabled = it
            storage.saveSettings()
        }
        addToggle("Aggressive Tracker & CNAME Block", storage.settings.adblockLevel == "aggressive") {
            storage.settings.adblockLevel = if (it) "aggressive" else "standard"
            storage.saveSettings()
        }
        addToggle("Resist Fingerprinting (LibreWolf)", storage.settings.resistFingerprinting) {
            storage.settings.resistFingerprinting = it
            storage.saveSettings()
        }

        val openBtn = TextView(context).apply {
            text = "Open Shields Settings →"
            textSize = 13.5f
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setPadding(0, (11 * density).toInt(), 0, (11 * density).toInt())
            background = GradientDrawable().apply {
                cornerRadius = 999f
                setColor(palette.accentColor)
            }
            setOnClickListener { d.dismiss(); onOpenFullShields() }
        }
        val lp = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT)
        lp.topMargin = (10 * density).toInt()
        card.addView(openBtn, lp)

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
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

        // Top quick-action pill bar matching clean glass dock aesthetic (Back, Forward, Reload, Star, New Tab, Private)
        val quickRow = LinearLayout(context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, 0, 0, (10 * density).toInt())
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

        fun addItem(title: String, badge: String? = null, cmd: String) {
            val row = LinearLayout(context).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                setPadding((10 * density).toInt(), (10 * density).toInt(), (10 * density).toInt(), (10 * density).toInt())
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
            card.addView(row)
        }

        addItem("New Private Tab", "Incognito", "newPrivateTab")
        if (storage.settings.readerViewExperiment) addItem("Reader View", null, "readerView")
        addItem("Find in Page", null, "findInPage")
        addItem("Desktop Site", if (tab.desktopMode) "ON" else "OFF", "toggleDesktop")
        addItem("Bookmarks", "${storage.bookmarks.size}", "url:lynxion://bookmarks")
        addItem("History", "${storage.history.size}", "url:lynxion://history")
        addItem("Downloads", "${storage.downloads.size}", "url:lynxion://downloads")
        addItem("Settings", null, "settings")

        d.setContentView(card)
        d.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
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
}
