package com.cartelemetry.app

import android.app.Activity
import android.content.Context
import androidx.credentials.CredentialManager
import androidx.credentials.GetCredentialRequest
import androidx.credentials.exceptions.GetCredentialCancellationException
import com.google.android.libraries.identity.googleid.GetSignInWithGoogleOption
import com.google.android.libraries.identity.googleid.GoogleIdTokenCredential
import com.google.firebase.FirebaseApp
import com.google.firebase.auth.FirebaseAuth
import com.google.firebase.auth.GoogleAuthProvider
import com.google.firebase.firestore.CollectionReference
import com.google.firebase.firestore.FirebaseFirestore
import com.google.firebase.firestore.Query
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.MutableStateFlow

/**
 * Google sign-in and the cloud copy of the alarm history (Firestore: users/{uid}/alarms).
 * Does nothing until google-services.json from your Firebase project is added; see android/README.md.
 */
object Account {
    val user = MutableStateFlow<String?>(null)
    var available = false
        private set
    private var webClientId = ""

    fun init(context: Context) {
        // Looked up by name because the resource only exists once google-services.json is added.
        val id = context.resources.getIdentifier("default_web_client_id", "string", context.packageName)
        available = id != 0 && FirebaseApp.getApps(context).isNotEmpty()
        if (!available) return
        webClientId = context.getString(id)
        show()
    }

    private fun show() {
        user.value = FirebaseAuth.getInstance().currentUser?.run { displayName ?: email ?: "Signed in" }
    }

    /** Opens Google's account picker. [done] gets an error message, or null when it worked or was cancelled. */
    suspend fun signIn(activity: Activity, done: (String?) -> Unit) {
        try {
            val request = GetCredentialRequest.Builder()
                .addCredentialOption(GetSignInWithGoogleOption.Builder(webClientId).build()).build()
            val credential = CredentialManager.create(activity).getCredential(activity, request).credential
            val token = GoogleIdTokenCredential.createFrom(credential.data).idToken
            FirebaseAuth.getInstance().signInWithCredential(GoogleAuthProvider.getCredential(token, null))
                .addOnSuccessListener { show(); download(); done(null) }
                .addOnFailureListener { done(it.message ?: "Sign-in failed") }
        } catch (e: CancellationException) {
            throw e
        } catch (e: GetCredentialCancellationException) {
            done(null)
        } catch (e: Exception) {
            done(e.message ?: "Sign-in failed")
        }
    }

    fun signOut() {
        if (available) FirebaseAuth.getInstance().signOut()
        user.value = null
    }

    private fun alarms(): CollectionReference? {
        if (!available) return null
        val uid = FirebaseAuth.getInstance().currentUser?.uid ?: return null
        return FirebaseFirestore.getInstance().collection("users").document(uid).collection("alarms")
    }

    /** Firestore keeps this while the phone is offline and sends it later. */
    fun upload(e: CarEvent) {
        alarms()?.document("${e.at}-${e.key}")?.set(mapOf("key" to e.key, "message" to e.message, "at" to e.at))
    }

    private fun download() {
        alarms()?.orderBy("at", Query.Direction.DESCENDING)?.limit(200)?.get()?.addOnSuccessListener { docs ->
            Repo.merge(docs.documents.mapNotNull { d ->
                CarEvent(d.getString("key") ?: return@mapNotNull null, d.getString("message").orEmpty(), d.getLong("at") ?: 0)
            })
        }
    }
}
