package io.github.paviogames.wardlight

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.ui.Modifier
import io.github.paviogames.wardlight.ui.BlocksHomeScreen
import io.github.paviogames.wardlight.ui.BlocksTheme

/** The app's first screen: the profile and the worlds. A game opens in BlocksActivity. */
class MainActivity : ComponentActivity() {
    override fun attachBaseContext(newBase: android.content.Context) = super.attachBaseContext(AppLanguage.wrap(newBase))

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            BlocksTheme {
                BlocksHomeScreen(
                    config = { BlocksConfig(versionLine = versionLine()) },
                    modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).safeDrawingPadding(),
                )
            }
        }
    }

    private fun versionLine(): String {
        val version = packageManager.getPackageInfo(packageName, 0).versionName ?: "?"
        return "App: Wardlight $version (commit ${BuildConfig.GIT_COMMIT})"
    }
}
