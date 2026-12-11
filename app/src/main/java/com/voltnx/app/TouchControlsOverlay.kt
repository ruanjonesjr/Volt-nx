package com.voltnx.app

import android.content.Context
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.MotionEvent
import android.widget.Button
import android.widget.FrameLayout

class TouchControlsOverlay(
    context: Context,
    private val onButtonChanged: (mask: Int, pressed: Boolean) -> Unit,
    private val onStickChanged: (x: Float, y: Float) -> Unit
) : FrameLayout(context) {

    companion object {
        const val BTN_A          = 1 shl 0
        const val BTN_B          = 1 shl 1
        const val BTN_X          = 1 shl 2
        const val BTN_Y          = 1 shl 3
        const val BTN_DPAD_UP    = 1 shl 4
        const val BTN_DPAD_DOWN  = 1 shl 5
        const val BTN_DPAD_LEFT  = 1 shl 6
        const val BTN_DPAD_RIGHT = 1 shl 7
        const val BTN_PLUS       = 1 shl 8
        const val BTN_MINUS      = 1 shl 9
    }

    private val activePointers = mutableMapOf<Int, Int>()

    init {
        setBackgroundColor(Color.TRANSPARENT)
        isClickable = false
        isFocusable = false

        addControlButton("▲", BTN_DPAD_UP,    dp(84),  dp(148), Gravity.BOTTOM or Gravity.START, dp(24), dp(92))
        addControlButton("▼", BTN_DPAD_DOWN,  dp(84),  dp(28),  Gravity.BOTTOM or Gravity.START, dp(24), dp(92))
        addControlButton("◀", BTN_DPAD_LEFT,  dp(24),  dp(88),  Gravity.BOTTOM or Gravity.START, dp(24), dp(92))
        addControlButton("▶", BTN_DPAD_RIGHT, dp(144), dp(88),  Gravity.BOTTOM or Gravity.START, dp(24), dp(92))

        addControlButton("Y", BTN_Y, dp(144), dp(148), Gravity.BOTTOM or Gravity.END, dp(24), dp(24))
        addControlButton("X", BTN_X, dp(84),  dp(208), Gravity.BOTTOM or Gravity.END, dp(24), dp(24))
        addControlButton("B", BTN_B, dp(84),  dp(88),  Gravity.BOTTOM or Gravity.END, dp(24), dp(24))
        addControlButton("A", BTN_A, dp(24),  dp(148), Gravity.BOTTOM or Gravity.END, dp(24), dp(24))

        addControlButton("-", BTN_MINUS, dp(24), dp(20), Gravity.TOP or Gravity.START, dp(24), dp(20))
        addControlButton("+", BTN_PLUS,  dp(24), dp(20), Gravity.TOP or Gravity.END,   dp(24), dp(20))
    }

    private fun addControlButton(
        label: String,
        mask: Int,
        marginHorizontal: Int,
        marginVertical: Int,
        gravity: Int,
        baseHoriz: Int,
        baseVert: Int
    ) {
        val btn = Button(context).apply {
            text = label
            textSize = 16f
            setTextColor(Color.WHITE)
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(Color.argb(115, 30, 30, 36))
                setStroke(dp(2), Color.argb(180, 255, 255, 255))
            }
            isClickable = false
            isFocusable = false
        }

        val lp = LayoutParams(dp(56), dp(56)).apply {
            this.gravity = gravity
            if (gravity and Gravity.START != 0) leftMargin = baseHoriz + marginHorizontal
            if (gravity and Gravity.END != 0) rightMargin = baseHoriz + marginHorizontal
            if (gravity and Gravity.TOP != 0) topMargin = baseVert + marginVertical
            if (gravity and Gravity.BOTTOM != 0) bottomMargin = baseVert + marginVertical
        }
        btn.tag = mask
        addView(btn, lp)
    }

    override fun onInterceptTouchEvent(ev: MotionEvent): Boolean = true

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val actionIndex = event.actionIndex
        val pointerId = event.getPointerId(actionIndex)
        val x = event.getX(actionIndex)
        val y = event.getY(actionIndex)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val hitMask = findButtonMaskAt(x, y)
                if (hitMask != 0) {
                    activePointers[pointerId] = hitMask
                    onButtonChanged(hitMask, true)
                    updateStickFromDpad()
                    return true
                }
                return false
            }

            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    val pid = event.getPointerId(i)
                    val prevMask = activePointers[pid] ?: 0
                    val newMask = findButtonMaskAt(event.getX(i), event.getY(i))
                    if (prevMask != newMask) {
                        if (prevMask != 0 && !isMaskHeldByOtherPointer(pid, prevMask)) {
                            onButtonChanged(prevMask, false)
                        }
                        if (newMask != 0) {
                            activePointers[pid] = newMask
                            onButtonChanged(newMask, true)
                        } else {
                            activePointers.remove(pid)
                        }
                    }
                }
                updateStickFromDpad()
                return activePointers.isNotEmpty()
            }

            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val releasedMask = activePointers.remove(pointerId)
                if (releasedMask != null && releasedMask != 0 && !isMaskHeldByOtherPointer(pointerId, releasedMask)) {
                    onButtonChanged(releasedMask, false)
                }
                updateStickFromDpad()
                return true
            }
        }
        return super.onTouchEvent(event)
    }

    private fun isMaskHeldByOtherPointer(excludePointerId: Int, mask: Int): Boolean {
        for ((pid, m) in activePointers) {
            if (pid != excludePointerId && m == mask) return true
        }
        return false
    }

    private fun findButtonMaskAt(x: Float, y: Float): Int {
        for (i in 0 until childCount) {
            val child = getChildAt(i)
            val mask = child.tag as? Int ?: continue
            if (x >= child.left && x <= child.right && y >= child.top && y <= child.bottom) {
                return mask
            }
        }
        return 0
    }

    private fun updateStickFromDpad() {
        var allMasks = 0
        for (m in activePointers.values) {
            allMasks = allMasks or m
        }
        var sx = 0f
        var sy = 0f
        if (allMasks and BTN_DPAD_LEFT != 0) sx -= 1f
        if (allMasks and BTN_DPAD_RIGHT != 0) sx += 1f
        if (allMasks and BTN_DPAD_UP != 0) sy -= 1f
        if (allMasks and BTN_DPAD_DOWN != 0) sy += 1f
        onStickChanged(sx, sy)
    }

    private fun dp(value: Int): Int =
        (value * resources.displayMetrics.density).toInt()
}
