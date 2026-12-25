package com.switchbuddy.app

import android.graphics.Color
import android.graphics.Typeface
import android.net.Uri
import android.os.Bundle
import android.view.Gravity
import android.view.ViewGroup
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import java.io.File

class MainActivity : AppCompatActivity() {

    private external fun nativeRunSelfTest(preset: String, cacheDir: String): String
    private external fun nativeRunNsoFile(path: String, preset: String, cacheDir: String): String

    private lateinit var logView: TextView
    private lateinit var presetSpinner: Spinner

    private val presetLabels = arrayOf(
        "Tecno Pova 7 (Helio G100 • 540p @ 30fps)",
        "Standard Handheld (720p @ 60fps)",
        "Flagship Adreno (720p @ 60fps)"
    )
    private val presetFlags = arrayOf("helio-g100", "default", "adreno")

    private val pickNso = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) {
            runOnPickedUri(uri)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#F0F7FF"))
            setPadding(48, 64, 48, 48)
        }

        val title = TextView(this).apply {
            text = "Switch Buddy"
            textSize = 28f
            setTypeface(null, Typeface.BOLD)
            setTextColor(Color.parseColor("#FF4554"))
            gravity = Gravity.CENTER
        }
        val subtitle = TextView(this).apply {
            text = "Easy Native Android Loader (arm64-v8a)"
            textSize = 14f
            setTextColor(Color.parseColor("#5A6C85"))
            gravity = Gravity.CENTER
            setPadding(0, 4, 0, 32)
        }

        presetSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(this@MainActivity, android.R.layout.simple_spinner_dropdown_item, presetLabels)
            setPadding(16, 16, 16, 16)
        }

        val btnPick = Button(this).apply {
            text = "Pick Game File (main.nso)"
            setBackgroundColor(Color.parseColor("#FF4554"))
            setTextColor(Color.WHITE)
            isAllCaps = false
            textSize = 16f
            setOnClickListener { pickNso.launch(arrayOf("*/*")) }
        }

        val btnTest = Button(this).apply {
            text = "Run Self-Test (Demo)"
            setBackgroundColor(Color.parseColor("#16A34A"))
            setTextColor(Color.WHITE)
            isAllCaps = false
            textSize = 16f
            setOnClickListener {
                val preset = presetFlags[presetSpinner.selectedItemPosition]
                logView.text = "Running native C++20 self-test...\n"
                Thread {
                    val result = nativeRunSelfTest(preset, cacheDir.absolutePath)
                    runOnUiThread { logView.text = result }
                }.start()
            }
        }

        logView = TextView(this).apply {
            text = "Ready! Pick an unencrypted main.nso file or tap Run Self-Test (Demo)."
            textSize = 12f
            typeface = Typeface.MONOSPACE
            setTextColor(Color.parseColor("#E2E8F0"))
            setBackgroundColor(Color.parseColor("#0F172A"))
            setPadding(28, 28, 28, 28)
        }
        val scroll = ScrollView(this).apply {
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f
            ).apply { topMargin = 28 }
            addView(logView)
        }

        root.addView(title)
        root.addView(subtitle)
        root.addView(presetSpinner)
        root.addView(btnPick, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = 20 })
        root.addView(btnTest, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = 16 })
        root.addView(scroll)
        setContentView(root)
    }

    private fun runOnPickedUri(uri: Uri) {
        val preset = presetFlags[presetSpinner.selectedItemPosition]
        logView.text = "Copying selected file into app cache and running loader...\n"
        Thread {
            try {
                val tempNso = File(cacheDir, "selected_main.nso")
                contentResolver.openInputStream(uri)?.use { input ->
                    tempNso.outputStream().use { output -> input.copyTo(output) }
                }
                val result = nativeRunNsoFile(tempNso.absolutePath, preset, cacheDir.absolutePath)
                runOnUiThread { logView.text = result }
            } catch (e: Exception) {
                runOnUiThread { logView.text = "Error: ${e.message}" }
            }
        }.start()
    }

    companion object {
        init {
            System.loadLibrary("switch_loader")
        }
    }
}
