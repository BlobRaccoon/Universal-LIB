package com.blobraccoon.universallib.launcher;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;

final class ControllerPattern extends Drawable {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float density;

    ControllerPattern(Context context, Typeface font) {
        density = context.getResources().getDisplayMetrics().density;
        paint.setColor(Color.argb(77, 255, 255, 255));
        paint.setStrokeWidth(2.5f);
        paint.setTextSize(17);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(font);
    }

    @Override public void draw(Canvas canvas) {
        canvas.save();
        canvas.clipRect(getBounds());
        canvas.translate(getBounds().left, getBounds().top);
        canvas.scale(density, density);
        float width = getBounds().width() / density;
        float height = getBounds().height() / density;
        for (float y = 0; y < height; y += 120) {
            for (float x = 0; x < width; x += 180) {
                circle(canvas, x + 30, y + 30, "A");
                circle(canvas, x + 90, y + 30, "B");
                circle(canvas, x + 150, y + 30, null);
                paint.setStyle(Paint.Style.STROKE);
                canvas.drawCircle(x + 150, y + 30, 8, paint);
                circle(canvas, x + 30, y + 90, "X");
                circle(canvas, x + 90, y + 90, "Y");
                circle(canvas, x + 150, y + 90, null);
                for (int line = -1; line <= 1; line++)
                    canvas.drawLine(x + 142, y + 90 + line * 6,
                            x + 158, y + 90 + line * 6, paint);
            }
        }
        canvas.restore();
    }

    private void circle(Canvas canvas, float x, float y, String label) {
        paint.setStyle(Paint.Style.STROKE);
        canvas.drawCircle(x, y, 17, paint);
        if (label != null) {
            paint.setStyle(Paint.Style.FILL);
            canvas.drawText(label, x, y + 6, paint);
        }
    }

    @Override public void setAlpha(int alpha) {
        paint.setAlpha(alpha * 77 / 255);
        invalidateSelf();
    }

    @Override public void setColorFilter(ColorFilter filter) {
        paint.setColorFilter(filter);
        invalidateSelf();
    }

    @SuppressWarnings("deprecation")
    @Override public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
