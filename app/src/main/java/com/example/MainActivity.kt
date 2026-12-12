package com.example

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.example.ui.theme.FridayTheme
import com.friday.platform.PermissionCoordinator
import com.friday.ui.FridayScreen
import com.friday.ui.FridayViewModel

class MainActivity : ComponentActivity() {

    private val viewModel: FridayViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()

        setContent {
            FridayTheme {
                val uiState by viewModel.uiState.collectAsStateWithLifecycle()

                val permissionLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.RequestMultiplePermissions(),
                ) { _ ->
                    viewModel.refreshPermissions()
                }

                val requestPerms = {
                    permissionLauncher.launch(PermissionCoordinator.requiredRuntimePermissions())
                }

                FridayScreen(
                    uiState = uiState,
                    onToggleAssistant = { viewModel.toggleAssistant(requestPerms) },
                    onRequestPermissions = requestPerms,
                    onSelectCategory = viewModel::selectCategory,
                    onSelectTab = viewModel::selectTab,
                    onSelectKnowledgeQuery = viewModel::runKnowledgeQuery,
                    onRunDiagnosticProbe = viewModel::runDiagnosticProbe,
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        viewModel.refreshPermissions()
    }
}
