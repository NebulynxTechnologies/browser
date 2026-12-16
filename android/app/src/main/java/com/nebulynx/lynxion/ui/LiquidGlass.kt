package com.nebulynx.lynxion.ui

import android.app.Activity
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.RenderEffect
import android.graphics.Shader
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.view.View
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowLayoutInfo
import androidx.window.layout.WindowMetricsCalculator
import com.nebulynx.lynxion.model.ThemePalette

data class DeviceLayoutInfo(
    val widthPx: Int,
    val heightPx: Int,
    val widthDp: Float,
    val heightDp: Float,
    val isPhoneLandscape: Boolean,
    val isTabletOrUnfolded: Boolean,
    val isExpandedSplit: Boolean,
    val isLargeLaptop: Boolean,
    val isDesktopEnvironment: Boolean,
    val hingeVerticalSplitPx: Int?,
    val hingeHorizontalSplitPx: Int?
) {
    fun tabColumns(userPrefCols: Int): Int = when {
        isLargeLaptop -> 4
        isTabletOrUnfolded || isPhoneLandscape -> maxOf(userPrefCols, 3)
        else -> userPrefCols.coerceIn(2, 3)
    }

    fun dockMaxWidthPx(density: Float): Int = when {
        isLargeLaptop -> (680f * density).toInt()
        isTabletOrUnfolded -> (620f * density).toInt()
        else -> Int.MAX_VALUE
    }

    fun tabCardHeightPx(density: Float): Int = when {
        isPhoneLandscape -> (162f * density).toInt()
        isTabletOrUnfolded -> (240f * density).toInt()
        else -> (216f * density).toInt()
    }
}

object DeviceLayout {
    fun measure(activity: Activity, layoutInfo: WindowLayoutInfo? = null): DeviceLayoutInfo {
        val metrics = WindowMetricsCalculator.getOrCreate().computeCurrentWindowMetrics(activity)
        val bounds = metrics.bounds
        val d = activity.resources.displayMetrics.density.coerceAtLeast(1f)
        val wPx = bounds.width()
        val hPx = bounds.height()
        val wDp = wPx / d
        val hDp = hPx / d

        val fold = layoutInfo?.displayFeatures?.filterIsInstance<FoldingFeature>()?.firstOrNull()
        val vertHingePx = if (fold != null && fold.orientation == FoldingFeature.Orientation.VERTICAL && fold.isSeparating) {
            fold.bounds.left
        } else null
        val horizHingePx = if (fold != null && fold.orientation == FoldingFeature.Orientation.HORIZONTAL && fold.isSeparating) {
            fold.bounds.top
        } else null

        val pm = activity.packageManager
        val uiModeType = activity.resources.configuration.uiMode and Configuration.UI_MODE_TYPE_MASK
        val isVr = uiModeType == Configuration.UI_MODE_TYPE_VR_HEADSET
        val isDeskMode = uiModeType == Configuration.UI_MODE_TYPE_DESK
        val hasPcFeature = pm.hasSystemFeature(PackageManager.FEATURE_PC) ||
            pm.hasSystemFeature("org.chromium.arc") ||
            pm.hasSystemFeature("org.chromium.arc.device_management")
        val hasDexFeature = pm.hasSystemFeature("com.sec.feature.desktopmode") && wDp >= 780f
        val isX86Rom = Build.SUPPORTED_ABIS.any { it.contains("x86", ignoreCase = true) } &&
            (wDp >= 720f || pm.hasSystemFeature("android.hardware.type.pc"))
        val brandModel = "${Build.MANUFACTURER} ${Build.BRAND} ${Build.MODEL}".lowercase()
        val isVrHardware = brandModel.contains("quest") || brandModel.contains("oculus") ||
            brandModel.contains("pico") || brandModel.contains("vive") || brandModel.contains("magic leap")
        val isDesktopEnv = hasPcFeature || isVr || isVrHardware || isDeskMode || hasDexFeature || isX86Rom

        val isExpanded = wDp >= 720f || vertHingePx != null
        return DeviceLayoutInfo(
            widthPx = wPx,
            heightPx = hPx,
            widthDp = wDp,
            heightDp = hDp,
            isPhoneLandscape = hDp < 480f && wDp < 900f,
            isTabletOrUnfolded = wDp >= 600f || vertHingePx != null,
            isExpandedSplit = isExpanded,
            isLargeLaptop = wDp >= 900f,
            isDesktopEnvironment = isDesktopEnv,
            hingeVerticalSplitPx = vertHingePx,
            hingeHorizontalSplitPx = horizHingePx
        )
    }
}

object LiquidGlass {

    fun canvasBackgroundDrawable(pal: ThemePalette, liquidGlass: Boolean, iosBaseBg: Int): Drawable {
        if (!liquidGlass) {
            return GradientDrawable().apply { setColor(iosBaseBg) }
        }
        val acc = pal.accentColor
        return if (pal.light) {
            val top = tintBlend(Color.parseColor("#EEF2FA"), acc, 0.14f)
            val mid = tintBlend(Color.parseColor("#F5F6FA"), acc, 0.06f)
            val bot = Color.parseColor("#E9ECF4")
            GradientDrawable(GradientDrawable.Orientation.TL_BR, intArrayOf(top, mid, bot))
        } else {
            val top = tintBlend(Color.parseColor("#161923"), acc, 0.18f)
            val mid = Color.parseColor("#0B0C10")
            val bot = tintBlend(Color.parseColor("#121319"), acc, 0.10f)
            GradientDrawable(GradientDrawable.Orientation.TL_BR, intArrayOf(top, mid, bot))
        }
    }

    fun cardDrawable(
        pal: ThemePalette,
        liquidGlass: Boolean,
        cornerDp: Float,
        density: Float,
        elevated: Boolean = false
    ): GradientDrawable {
        if (!liquidGlass) {
            val fill = if (elevated) pal.surfaceElevated else pal.surface
            return GradientDrawable().apply {
                cornerRadius = cornerDp * density
                setColor(fill)
                setStroke((0.8f * density).toInt().coerceAtLeast(1), pal.border)
            }
        }
        val colors = if (pal.light) {
            if (elevated) {
                intArrayOf(Color.argb(232, 255, 255, 255), Color.argb(198, 240, 243, 250))
            } else {
                intArrayOf(Color.argb(218, 255, 255, 255), Color.argb(182, 246, 248, 253))
            }
        } else {
            if (elevated) {
                intArrayOf(Color.argb(186, 54, 56, 66), Color.argb(150, 32, 34, 42))
            } else {
                intArrayOf(Color.argb(172, 42, 44, 52), Color.argb(136, 24, 25, 31))
            }
        }
        val rim = if (pal.light) Color.argb(195, 255, 255, 255) else Color.argb(72, 255, 255, 255)
        return GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, colors).apply {
            cornerRadius = cornerDp * density
            setStroke((1.1f * density).toInt().coerceAtLeast(1), rim)
        }
    }

    fun pillDrawable(
        pal: ThemePalette,
        liquidGlass: Boolean,
        density: Float,
        compact: Boolean = false,
        oval: Boolean = false
    ): GradientDrawable {
        if (!liquidGlass) {
            val fill = if (compact) {
                if (pal.light) Color.argb(210, 255, 255, 255) else Color.argb(200, 34, 34, 38)
            } else {
                if (pal.light) Color.argb(242, 255, 255, 255) else Color.argb(235, 34, 34, 38)
            }
            val stroke = if (pal.light) Color.argb(46, 0, 0, 0) else Color.argb(60, 255, 255, 255)
            return GradientDrawable().apply {
                shape = if (oval) GradientDrawable.OVAL else GradientDrawable.RECTANGLE
                if (!oval) cornerRadius = 999f
                setColor(fill)
                setStroke((1f * density).toInt().coerceAtLeast(1), stroke)
            }
        }

        val colors = if (pal.light) {
            if (compact) {
                intArrayOf(Color.argb(196, 255, 255, 255), Color.argb(150, 232, 238, 248))
            } else {
                intArrayOf(Color.argb(226, 255, 255, 255), Color.argb(180, 238, 242, 251))
            }
        } else {
            if (compact) {
                intArrayOf(Color.argb(155, 62, 64, 76), Color.argb(115, 28, 30, 38))
            } else {
                intArrayOf(Color.argb(182, 66, 68, 82), Color.argb(140, 30, 32, 40))
            }
        }
        val rim = if (pal.light) Color.argb(215, 255, 255, 255) else Color.argb(95, 255, 255, 255)
        return GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, colors).apply {
            shape = if (oval) GradientDrawable.OVAL else GradientDrawable.RECTANGLE
            if (!oval) cornerRadius = 999f
            setStroke((1.2f * density).toInt().coerceAtLeast(1), rim)
        }
    }

    fun accentPillDrawable(pal: ThemePalette, liquidGlass: Boolean, density: Float): GradientDrawable {
        val acc = pal.accentColor
        if (!liquidGlass) {
            return GradientDrawable().apply {
                cornerRadius = 999f
                setColor(acc)
            }
        }
        val top = tintBlend(acc, Color.WHITE, 0.24f)
        val bot = tintBlend(acc, Color.BLACK, 0.10f)
        val rim = Color.argb(135, 255, 255, 255)
        return GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(top, bot)).apply {
            cornerRadius = 999f
            setStroke((1f * density).toInt().coerceAtLeast(1), rim)
        }
    }

    fun applyBackdropBlur(view: View, enable: Boolean, radiusDp: Float = 16f) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            if (enable) {
                val px = (radiusDp * view.resources.displayMetrics.density).coerceAtLeast(4f)
                view.setRenderEffect(RenderEffect.createBlurEffect(px, px, Shader.TileMode.CLAMP))
            } else {
                view.setRenderEffect(null)
            }
        }
    }

    private fun tintBlend(base: Int, target: Int, ratio: Float): Int {
        val inv = 1f - ratio
        val r = (Color.red(base) * inv + Color.red(target) * ratio).toInt().coerceIn(0, 255)
        val g = (Color.green(base) * inv + Color.green(target) * ratio).toInt().coerceIn(0, 255)
        val b = (Color.blue(base) * inv + Color.blue(target) * ratio).toInt().coerceIn(0, 255)
        return Color.rgb(r, g, b)
    }
}
