package com.nebulynx.lynxion.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.VectorConverter
import androidx.compose.animation.core.VisibilityThreshold
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.Icon
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.lerp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.util.fastCoerceIn
import androidx.compose.ui.util.lerp
import com.kyant.backdrop.Backdrop
import com.kyant.backdrop.backdrops.LayerBackdrop
import com.kyant.backdrop.backdrops.layerBackdrop
import com.kyant.backdrop.backdrops.rememberBackdrop
import com.kyant.backdrop.backdrops.rememberCombinedBackdrop
import com.kyant.backdrop.backdrops.rememberLayerBackdrop
import com.kyant.backdrop.drawBackdrop
import com.kyant.backdrop.effects.blur
import com.kyant.backdrop.effects.lens
import com.kyant.backdrop.effects.vibrancy
import com.kyant.backdrop.highlight.Highlight
import com.kyant.backdrop.shadow.InnerShadow
import com.kyant.backdrop.shadow.Shadow
import com.nebulynx.lynxion.R
import com.nebulynx.lynxion.model.ThemePalette
import kotlinx.coroutines.launch

val LynxionFont = FontFamily(Font(R.font.outfit))

object LynxionSprings {
    val Fluid = spring<Float>(dampingRatio = 0.78f, stiffness = 360f)
    val MorphDp = spring<Dp>(dampingRatio = 0.80f, stiffness = 380f)
    val Snappy = spring<Float>(dampingRatio = 0.72f, stiffness = 500f)
    val Bouncy = spring<Float>(dampingRatio = 0.62f, stiffness = 420f)
}

@Composable
fun LynxionAmbientBackdropCanvas(
    backdrop: LayerBackdrop,
    palette: ThemePalette,
    liquidGlass: Boolean,
    accentTint: Boolean,
    modifier: Modifier = Modifier,
    content: @Composable BoxScope.() -> Unit = {}
) {
    val accent = Color(palette.accentColor)
    val baseBg = if (liquidGlass) {
        if (palette.light) Color(0xFFECEFF6) else Color(0xFF0A0B10)
    } else {
        if (accentTint) Color(palette.bgPrimary) else if (palette.light) Color(0xFFF2F2F7) else Color(0xFF000000)
    }

    Box(modifier = modifier.fillMaxSize()) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .layerBackdrop(backdrop)
                .drawBehind {
                    drawRect(baseBg)
                    if (liquidGlass) {
                        drawCircle(
                            brush = Brush.radialGradient(
                                colors = listOf(
                                    accent.copy(alpha = if (palette.light) 0.24f else 0.28f),
                                    Color.Transparent
                                ),
                                center = Offset(size.width * 0.18f, size.height * 0.14f),
                                radius = size.maxDimension * 0.55f
                            )
                        )
                        drawCircle(
                            brush = Brush.radialGradient(
                                colors = listOf(
                                    Color(0xFF8B5CF6).copy(alpha = if (palette.light) 0.16f else 0.22f),
                                    Color.Transparent
                                ),
                                center = Offset(size.width * 0.86f, size.height * 0.78f),
                                radius = size.maxDimension * 0.50f
                            )
                        )
                    }
                }
        )
        Box(
            modifier = Modifier
                .fillMaxSize(),
            content = content
        )
    }
}

fun Modifier.lynxionGlassSurface(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    cornerRadius: Dp = 18.dp,
    elevated: Boolean = false,
    tintOverride: Color = Color.Unspecified
): Modifier {
    val shape = RoundedCornerShape(cornerRadius)
    if (!liquidGlass) {
        val fill = if (tintOverride != Color.Unspecified) {
            tintOverride
        } else if (palette.light) {
            if (elevated) Color(0xFFF7F7FA) else Color.White
        } else {
            if (elevated) Color(0xFF27272B) else Color(0xFF1C1C1E)
        }
        val border = if (palette.light) Color(0xFFE5E5EA) else Color(0xFF38383A)
        return this
            .clip(shape)
            .background(fill, shape)
            .border(0.75.dp, border, shape)
    }

    val surfaceFill = if (tintOverride != Color.Unspecified) {
        tintOverride
    } else if (palette.light) {
        Color.White.copy(alpha = if (elevated) 0.66f else 0.52f)
    } else {
        Color(0xFF22242E).copy(alpha = if (elevated) 0.62f else 0.46f)
    }

    return this.drawBackdrop(
        backdrop = backdrop,
        shape = { shape },
        effects = {
            vibrancy()
            blur(if (elevated) 16f.dp.toPx() else 12f.dp.toPx())
            lens(8f.dp.toPx(), 16f.dp.toPx(), depthEffect = true)
        },
        highlight = { Highlight.Ambient },
        shadow = {
            Shadow(
                radius = if (elevated) 14f.dp else 8f.dp,
                color = Color.Black.copy(alpha = if (palette.light) 0.08f else 0.30f)
            )
        },
        onDrawSurface = {
            drawRect(surfaceFill)
        }
    )
}

fun Modifier.lynxionContrastDockPill(
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    cornerRadius: Dp = 999.dp
): Modifier {
    val shape = RoundedCornerShape(cornerRadius)
    val contrastTint = if (palette.light) Color.White.copy(alpha = if (liquidGlass) 0.72f else 0.90f)
    else Color.Black.copy(alpha = if (liquidGlass) 0.54f else 0.78f)
    val subtleBorder = if (palette.light) Color.Black.copy(alpha = 0.08f) else Color.White.copy(alpha = 0.14f)

    if (!liquidGlass) {
        return this
            .clip(shape)
            .background(contrastTint, shape)
            .border(0.7.dp, subtleBorder, shape)
    }

    return this.drawBackdrop(
        backdrop = backdrop,
        shape = { shape },
        effects = {
            vibrancy()
            blur(22f.dp.toPx())
            lens(9f.dp.toPx(), 18f.dp.toPx(), depthEffect = true)
        },
        highlight = { Highlight.Ambient },
        shadow = {
            Shadow(
                radius = 12f.dp,
                color = Color.Black.copy(alpha = if (palette.light) 0.10f else 0.34f)
            )
        },
        onDrawSurface = {
            drawRect(contrastTint)
        }
    )
}

@Composable
fun LynxionLiquidPillButton(
    onClick: () -> Unit,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    modifier: Modifier = Modifier,
    accentFilled: Boolean = false,
    contrastDock: Boolean = false,
    contentPadding: PaddingValues = PaddingValues(horizontal = 14.dp, vertical = 8.dp),
    content: @Composable RowScope.() -> Unit
) {
    val accent = Color(palette.accentColor)
    val currentOnClick by rememberUpdatedState(onClick)
    var pressed by remember { mutableStateOf(false) }
    val pressScale by animateFloatAsState(
        targetValue = if (pressed) 0.94f else 1f,
        animationSpec = LynxionSprings.Bouncy,
        label = "pillScale"
    )

    val contrastFill = if (accentFilled) {
        accent.copy(alpha = if (liquidGlass) 0.88f else 1f)
    } else if (contrastDock) {
        if (palette.light) Color.White.copy(alpha = if (liquidGlass) 0.72f else 0.90f)
        else Color.Black.copy(alpha = if (liquidGlass) 0.54f else 0.78f)
    } else {
        if (palette.light) Color.White.copy(alpha = 0.56f)
        else Color(0xFF282A36).copy(alpha = 0.54f)
    }

    val pillMod = if (liquidGlass) {
        modifier
            .graphicsLayer { scaleX = pressScale; scaleY = pressScale }
            .drawBackdrop(
                backdrop = backdrop,
                shape = { CircleShape },
                effects = {
                    vibrancy()
                    blur(if (contrastDock) 22f.dp.toPx() else 14f.dp.toPx())
                    lens(10f.dp.toPx(), 20f.dp.toPx())
                },
                highlight = { Highlight.Default },
                shadow = { Shadow(radius = 10f.dp, color = Color.Black.copy(alpha = if (palette.light) 0.10f else 0.30f)) },
                onDrawSurface = { drawRect(contrastFill) }
            )
    } else {
        val bg = if (accentFilled) accent else if (contrastDock) contrastFill else Color(palette.surfaceElevated)
        val bd = if (contrastDock) (if (palette.light) Color.Black.copy(alpha = 0.08f) else Color.White.copy(alpha = 0.14f)) else Color(palette.border)
        modifier
            .graphicsLayer { scaleX = pressScale; scaleY = pressScale }
            .clip(CircleShape)
            .background(bg, CircleShape)
            .border(0.75.dp, bd, CircleShape)
    }

    Row(
        modifier = pillMod
            .pointerInput(Unit) {
                detectTapGestures(
                    onPress = {
                        pressed = true
                        tryAwaitRelease()
                        pressed = false
                    },
                    onTap = { currentOnClick() }
                )
            }
            .defaultMinSize(minHeight = 40.dp)
            .padding(contentPadding),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically,
        content = content
    )
}

/**
 * Toggle modeled directly on Kyant0/AndroidLiquidGlass LiquidToggle when liquidGlass=true,
 * falling back cleanly to Material3 Switch when liquidGlass=false.
 */
@Composable
fun LynxionLiquidSwitch(
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    accentColor: Color,
    isLight: Boolean,
    modifier: Modifier = Modifier
) {
    if (!liquidGlass) {
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            modifier = modifier,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = Color(0xFF34C759),
                uncheckedThumbColor = Color.White,
                uncheckedTrackColor = if (isLight) Color(0xFFD1D1D6) else Color(0xFF39393D)
            )
        )
        return
    }

    val isLtr = LocalLayoutDirection.current == LayoutDirection.Ltr
    val currentChecked by rememberUpdatedState(checked)
    val currentOnChange by rememberUpdatedState(onCheckedChange)
    val trackBgColor by animateColorAsState(
        targetValue = if (checked) Color(0xFF34C759) else if (isLight) Color(0x45787880) else Color(0x66585862),
        animationSpec = spring(stiffness = 500f),
        label = "trackCol"
    )
    val thumbOffsetFraction by animateFloatAsState(
        targetValue = if (checked) 1f else 0f,
        animationSpec = LynxionSprings.Bouncy,
        label = "thumbFrac"
    )
    var dragging by remember { mutableStateOf(false) }
    var dragAccum by remember { mutableFloatStateOf(0f) }
    val pressProgress by animateFloatAsState(
        targetValue = if (dragging) 1f else 0f,
        animationSpec = LynxionSprings.Snappy,
        label = "pressProg"
    )

    val trackBackdrop = rememberLayerBackdrop()

    Box(
        modifier = modifier
            .semantics { role = Role.Switch }
            .pointerInput(Unit) {
                detectTapGestures(
                    onPress = {
                        dragging = true
                        tryAwaitRelease()
                        dragging = false
                    },
                    onTap = { currentOnChange(!currentChecked) }
                )
            }
            .pointerInput(Unit) {
                detectHorizontalDragGestures(
                    onDragStart = { dragging = true; dragAccum = 0f },
                    onDragCancel = { dragging = false; dragAccum = 0f },
                    onDragEnd = {
                        val effectiveDx = if (isLtr) dragAccum else -dragAccum
                        if (effectiveDx > 16f && !currentChecked) currentOnChange(true)
                        else if (effectiveDx < -16f && currentChecked) currentOnChange(false)
                        dragging = false
                        dragAccum = 0f
                    },
                    onHorizontalDrag = { _, dx -> dragAccum += dx }
                )
            },
        contentAlignment = Alignment.CenterStart
    ) {
        Box(
            modifier = Modifier
                .layerBackdrop(trackBackdrop)
                .clip(CircleShape)
                .drawBehind { drawRect(trackBgColor) }
                .size(58.dp, 30.dp)
        )

        Box(
            modifier = Modifier
                .graphicsLayer {
                    val pad = 3.dp.toPx()
                    val dragRange = (58.dp - 34.dp).toPx() - pad * 2f
                    translationX = if (isLtr) lerp(pad, pad + dragRange, thumbOffsetFraction)
                    else lerp(-pad, -(pad + dragRange), thumbOffsetFraction)
                    val s = lerp(1f, 1.15f, pressProgress)
                    scaleX = s
                    scaleY = s
                }
                .drawBackdrop(
                    backdrop = rememberCombinedBackdrop(
                        backdrop,
                        rememberBackdrop(trackBackdrop) { drawBd ->
                            val sx = lerp(0.68f, 0.80f, pressProgress)
                            val sy = lerp(0f, 0.78f, pressProgress)
                            scale(sx, sy) { drawBd() }
                        }
                    ),
                    shape = { CircleShape },
                    effects = {
                        blur(6f.dp.toPx() * (1f - pressProgress))
                        lens(
                            4f.dp.toPx() * pressProgress,
                            8f.dp.toPx() * pressProgress,
                            chromaticAberration = true
                        )
                    },
                    highlight = {
                        Highlight.Ambient.copy(alpha = 0.4f + 0.5f * pressProgress)
                    },
                    shadow = {
                        Shadow(radius = 4.dp, color = Color.Black.copy(alpha = 0.14f))
                    },
                    onDrawSurface = {
                        drawRect(Color.White.copy(alpha = 1f - 0.35f * pressProgress))
                    }
                )
                .size(34.dp, 24.dp)
        )
    }
}

@Composable
fun LynxionSettingsNavRow(
    title: String,
    subtitle: String? = null,
    valueLabel: String = "",
    iconRes: Int? = null,
    palette: ThemePalette,
    isSelectedSplit: Boolean = false,
    showDivider: Boolean = true,
    onClick: () -> Unit,
    onLongClick: (() -> Unit)? = null
) {
    val textPrimary = Color(palette.textPrimary)
    val textMuted = Color(palette.textMuted)
    val accent = Color(palette.accentColor)
    val sep = if (palette.light) Color(0xFFE5E5EA).copy(alpha = 0.65f) else Color(0xFF38383A).copy(alpha = 0.65f)

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .then(
                if (isSelectedSplit) Modifier.background(accent.copy(alpha = 0.16f)) else Modifier
            )
            .clickable(onClick = onClick)
            .then(
                if (onLongClick != null) {
                    Modifier.pointerInput(Unit) {
                        detectTapGestures(
                            onTap = { onClick() },
                            onLongPress = { onLongClick() }
                        )
                    }
                } else Modifier
            )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 13.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            if (iconRes != null) {
                Icon(
                    painter = painterResource(iconRes),
                    contentDescription = null,
                    tint = if (isSelectedSplit) accent else textPrimary.copy(alpha = 0.85f),
                    modifier = Modifier
                        .size(20.dp)
                        .padding(end = 0.dp)
                )
                Spacer(Modifier.width(13.dp))
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    color = if (isSelectedSplit) accent else textPrimary,
                    fontFamily = LynxionFont,
                    fontSize = 15.5.sp,
                    fontWeight = if (isSelectedSplit) FontWeight.SemiBold else FontWeight.Normal,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                if (!subtitle.isNullOrBlank()) {
                    Text(
                        text = subtitle,
                        color = textMuted,
                        fontFamily = LynxionFont,
                        fontSize = 12.sp,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
            if (valueLabel.isNotBlank()) {
                Spacer(Modifier.width(8.dp))
                Text(
                    text = valueLabel,
                    color = textMuted,
                    fontFamily = LynxionFont,
                    fontSize = 14.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Spacer(Modifier.width(6.dp))
            Text(
                text = "›",
                color = textMuted,
                fontSize = 20.sp
            )
        }
        if (showDivider) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = if (iconRes != null) 49.dp else 16.dp)
                    .height(0.6.dp)
                    .background(sep)
            )
        }
    }
}

@Composable
fun LynxionSettingsToggleRow(
    title: String,
    subtitle: String? = null,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    showDivider: Boolean = true
) {
    val textPrimary = Color(palette.textPrimary)
    val textMuted = Color(palette.textMuted)
    val accent = Color(palette.accentColor)
    val sep = if (palette.light) Color(0xFFE5E5EA).copy(alpha = 0.65f) else Color(0xFF38383A).copy(alpha = 0.65f)

    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 11.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(end = 10.dp)
            ) {
                Text(
                    text = title,
                    color = textPrimary,
                    fontFamily = LynxionFont,
                    fontSize = 15.5.sp
                )
                if (!subtitle.isNullOrBlank()) {
                    Text(
                        text = subtitle,
                        color = textMuted,
                        fontFamily = LynxionFont,
                        fontSize = 12.sp
                    )
                }
            }
            LynxionLiquidSwitch(
                checked = checked,
                onCheckedChange = onCheckedChange,
                backdrop = backdrop,
                liquidGlass = liquidGlass,
                accentColor = accent,
                isLight = palette.light
            )
        }
        if (showDivider) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 16.dp)
                    .height(0.6.dp)
                    .background(sep)
            )
        }
    }
}

@Composable
fun LynxionSettingsChoiceRow(
    title: String,
    selected: Boolean,
    palette: ThemePalette,
    swatchColor: Color? = null,
    showDivider: Boolean = true,
    onClick: () -> Unit
) {
    val textPrimary = Color(palette.textPrimary)
    val accent = Color(palette.accentColor)
    val sep = if (palette.light) Color(0xFFE5E5EA).copy(alpha = 0.65f) else Color(0xFF38383A).copy(alpha = 0.65f)

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 13.5.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            if (swatchColor != null) {
                Box(
                    modifier = Modifier
                        .size(16.dp)
                        .clip(CircleShape)
                        .background(swatchColor)
                )
                Spacer(Modifier.width(12.dp))
            }
            Text(
                text = title,
                color = textPrimary,
                fontFamily = LynxionFont,
                fontSize = 15.5.sp,
                modifier = Modifier.weight(1f)
            )
            if (selected) {
                Text(
                    text = "✓",
                    color = accent,
                    fontFamily = LynxionFont,
                    fontSize = 17.sp,
                    fontWeight = FontWeight.Bold
                )
            }
        }
        if (showDivider) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 16.dp)
                    .height(0.6.dp)
                    .background(sep)
            )
        }
    }
}

@Composable
fun LynxionSearchField(
    query: String,
    onQueryChange: (String) -> Unit,
    hint: String,
    backdrop: Backdrop,
    liquidGlass: Boolean,
    palette: ThemePalette,
    modifier: Modifier = Modifier
) {
    val textPrimary = Color(palette.textPrimary)
    val textMuted = Color(palette.textMuted)

    Box(
        modifier = modifier
            .fillMaxWidth()
            .height(42.dp)
            .lynxionGlassSurface(backdrop, liquidGlass, palette, cornerRadius = 13.dp, elevated = true)
            .padding(horizontal = 14.dp),
        contentAlignment = Alignment.CenterStart
    ) {
        if (query.isEmpty()) {
            Text(
                text = hint,
                color = textMuted,
                fontFamily = LynxionFont,
                fontSize = 14.5.sp
            )
        }
        BasicTextField(
            value = query,
            onValueChange = onQueryChange,
            singleLine = true,
            textStyle = TextStyle(
                color = textPrimary,
                fontFamily = LynxionFont,
                fontSize = 14.5.sp
            ),
            cursorBrush = SolidColor(Color(palette.accentColor)),
            modifier = Modifier.fillMaxWidth()
        )
    }
}

@Composable
fun LynxionSectionLabel(text: String, palette: ThemePalette) {
    Text(
        text = text,
        color = Color(palette.textMuted),
        fontFamily = LynxionFont,
        fontSize = 12.sp,
        fontWeight = FontWeight.Bold,
        letterSpacing = 0.8.sp,
        modifier = Modifier.padding(start = 14.dp, top = 16.dp, bottom = 6.dp)
    )
}
