package com.nebulynx.lynxion.ui

import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.nebulynx.lynxion.R
import com.nebulynx.lynxion.model.TabRecord
import com.nebulynx.lynxion.model.ThemePalette

class TabGridAdapter(
    private val tabs: List<TabRecord>,
    private var activeTabId: Long,
    private var palette: ThemePalette,
    private var liquidGlass: Boolean = true,
    private var cardHeightPx: Int = 0,
    private val onSelect: (TabRecord) -> Unit,
    private val onClose: (TabRecord) -> Unit
) : RecyclerView.Adapter<TabGridAdapter.VH>() {

    class VH(v: View) : RecyclerView.ViewHolder(v) {
        val root: LinearLayout = v.findViewById(R.id.tabCardRoot)
        val icon: ImageView = v.findViewById(R.id.tabCardIcon)
        val privateTag: TextView = v.findViewById(R.id.tabCardPrivateTag)
        val title: TextView = v.findViewById(R.id.tabCardTitle)
        val close: TextView = v.findViewById(R.id.tabCardClose)
        val preview: ImageView = v.findViewById(R.id.tabCardPreview)
        val host: TextView = v.findViewById(R.id.tabCardHost)
    }

    fun updateState(newActiveId: Long, newPalette: ThemePalette, glass: Boolean = liquidGlass, heightPx: Int = cardHeightPx) {
        activeTabId = newActiveId
        palette = newPalette
        liquidGlass = glass
        cardHeightPx = heightPx
        notifyDataSetChanged()
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): VH {
        val v = LayoutInflater.from(parent.context).inflate(R.layout.item_tab_card, parent, false)
        return VH(v)
    }

    override fun getItemCount(): Int = tabs.size

    override fun onBindViewHolder(h: VH, position: Int) {
        val tab = tabs[position]
        val isActive = tab.id == activeTabId
        val density = h.itemView.resources.displayMetrics.density

        if (cardHeightPx > 0) {
            h.root.layoutParams = h.root.layoutParams.apply { height = cardHeightPx }
        }

        h.root.background = if (tab.isPrivate) {
            GradientDrawable().apply {
                shape = GradientDrawable.RECTANGLE
                cornerRadius = 18f * density
                setColor(if (liquidGlass) Color.argb(195, 29, 21, 44) else Color.parseColor("#1B1528"))
                setStroke(((if (isActive) 2.2f else 1.1f) * density).toInt(), if (isActive) palette.accentColor else Color.argb(95, 168, 85, 247))
            }
        } else {
            LiquidGlass.cardDrawable(palette, liquidGlass, 18f, density, elevated = false).apply {
                if (isActive) setStroke((2.2f * density).toInt(), palette.accentColor)
            }
        }

        h.icon.setImageResource(if (palette.light) R.drawable.symbolic_light else R.drawable.symbolic_dark)
        h.privateTag.visibility = if (tab.isPrivate) View.VISIBLE else View.GONE
        h.title.text = tab.title.ifBlank { if (tab.isPrivate) "Private Tab" else "New Tab" }
        h.title.setTextColor(palette.textPrimary)
        h.close.setTextColor(palette.textMuted)

        if (tab.thumbnail != null) {
            h.preview.scaleType = ImageView.ScaleType.CENTER_CROP
            h.preview.setImageBitmap(tab.thumbnail)
            h.preview.setBackgroundColor(palette.bgPrimary)
        } else {
            h.preview.scaleType = ImageView.ScaleType.CENTER
            h.preview.setImageResource(if (palette.light) R.drawable.symbolic_light else R.drawable.symbolic_dark)
            h.preview.setBackgroundColor(palette.surfaceElevated)
        }

        val hostLabel = if (tab.url.startsWith("http")) {
            (Uri.parse(tab.url).host ?: tab.url).removePrefix("www.")
        } else {
            tab.url
        }
        h.host.text = hostLabel
        h.host.background = GradientDrawable().apply {
            cornerRadius = 999f
            setColor(Color.argb(190, 20, 20, 24))
        }

        h.root.setOnClickListener { onSelect(tab) }
        h.close.setOnClickListener { onClose(tab) }
    }
}
