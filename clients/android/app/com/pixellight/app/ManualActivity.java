package com.pixellight.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowInsets;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.util.regex.Pattern;

/** Shows the manual from the package. The pages get nothing else: no network, no other files, no JavaScript. */
public class ManualActivity extends Activity {
    private static final String FOLDER = "program/manual/";
    /** A made-up address, because a page from file:// could reach other files. Nothing is ever asked for there. */
    private static final String HOST = "manual.pixellight.invalid";
    private static final Pattern FILE = Pattern.compile("(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\\.(html|css|jpg|png|svg)");
    private static final Pattern LANGUAGE = Pattern.compile("[a-z]{2}");

    private WebView page;

    static boolean show(Activity from, String language) {
        if (!LANGUAGE.matcher(language).matches() || !isThere(from, language + ".html"))
            return false;
        from.startActivity(new Intent(from, ManualActivity.class).putExtra("language", language));
        return true;
    }

    private static boolean isThere(Context context, String name) {
        try {
            context.getAssets().open(FOLDER + name).close();
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String language = String.valueOf(getIntent().getStringExtra("language"));
        try {
            page = new WebView(this);
        } catch (RuntimeException e) { // the WebView of Android can be missing or in the middle of an update
            Log.w("PixelLight", "The manual cannot be shown", e);
            finish();
            return;
        }
        WebSettings settings = page.getSettings();
        settings.setJavaScriptEnabled(false);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        settings.setBlockNetworkLoads(true);
        settings.setBuiltInZoomControls(true);
        settings.setDisplayZoomControls(false);
        page.setBackgroundColor(getColor(R.color.ground));
        page.setWebViewClient(new Pages());
        FrameLayout frame = new FrameLayout(this);
        frame.addView(page);
        frame.setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return WindowInsets.CONSUMED;
        });
        setContentView(frame);
        if (state == null || page.restoreState(state) == null)
            page.loadUrl("https://" + HOST + "/" + (LANGUAGE.matcher(language).matches() ? language : "en") + ".html");
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        if (page != null)
            page.saveState(state);
    }

    @Override
    public void onBackPressed() {
        if (page != null && page.canGoBack())
            page.goBack();
        else
            finish();
    }

    @Override
    protected void onDestroy() {
        if (page != null)
            page.destroy();
        super.onDestroy();
    }

    private class Pages extends WebViewClient {
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
            Uri address = request.getUrl();
            String name = isOurs(address) ? String.valueOf(address.getPath()).replaceFirst("^/", "") : "";
            var match = FILE.matcher(name);
            if (match.matches())
                try {
                    return new WebResourceResponse(typeOf(match.group(1)), "utf-8", getAssets().open(FOLDER + name));
                } catch (IOException e) {
                    Log.w("PixelLight", "The manual has no " + name);
                }
            return new WebResourceResponse("text/plain", "utf-8", 404, "Not found", null, new ByteArrayInputStream(new byte[0]));
        }

        /** Links to other pages, such as the sources of the photos, go to the browser. */
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            Uri address = request.getUrl();
            if (isOurs(address))
                return false;
            if ("https".equals(address.getScheme()) && request.hasGesture())
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, address).addCategory(Intent.CATEGORY_BROWSABLE));
                } catch (ActivityNotFoundException e) {
                    Log.w("PixelLight", "There is no browser", e);
                }
            return true;
        }

        /** Otherwise Android would end the whole program. */
        @Override
        public boolean onRenderProcessGone(WebView view, RenderProcessGoneDetail detail) {
            finish();
            return true;
        }

        private boolean isOurs(Uri address) {
            return "https".equals(address.getScheme()) && HOST.equals(address.getAuthority());
        }

        private String typeOf(String ending) {
            switch (ending) {
                case "html": return "text/html";
                case "css": return "text/css";
                case "jpg": return "image/jpeg";
                case "svg": return "image/svg+xml";
                default: return "image/png";
            }
        }
    }
}
