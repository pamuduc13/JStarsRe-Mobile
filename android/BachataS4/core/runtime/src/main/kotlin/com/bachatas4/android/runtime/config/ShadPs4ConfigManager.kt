package com.bachatas4.android.runtime.config

import com.bachatas4.android.runtime.settings.ResolvedRuntimeProfile
import com.bachatas4.android.runtime.settings.ShadPs4JsonCodec
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put

object ShadPs4ConfigManager {
    private val json = Json { prettyPrint = true }

    fun applyAndroidCompatibilityProfile(runtimeRoot: Path) {
        val config = runtimeRoot.resolve(".local/share/shadPS4/config.json")
        Files.createDirectories(config.parent)
        val root = if (Files.exists(config)) {
            json.parseToJsonElement(Files.newBufferedReader(config).use { it.readText() }).jsonObject
        } else {
            JsonObject(emptyMap())
        }
        val vulkan = root["Vulkan"]?.jsonObject ?: JsonObject(emptyMap())
        val updatedVulkan = buildJsonObject {
            vulkan.forEach(::put)
            put("pipeline_cache_enabled", true)
            put("pipeline_cache_archived", false)
            put("vkvalidation_core_enabled", false)
        }
        val general = buildJsonObject {
            root["General"]?.jsonObject?.forEach(::put)
            put("dev_kit_mode", false)
        }
        val log = buildJsonObject {
            root["Log"]?.jsonObject?.forEach(::put)
            put("sync", false)
        }
        val updatedRoot = buildJsonObject {
            root.forEach(::put)
            put("General", general)
            put("Log", log)
            put("Vulkan", updatedVulkan)
        }
        val temporary = config.resolveSibling("${config.fileName}.tmp")
        Files.newBufferedWriter(temporary).use { writer -> writer.write(json.encodeToString(updatedRoot)) }
        Files.move(
            temporary,
            config,
            StandardCopyOption.REPLACE_EXISTING,
            StandardCopyOption.ATOMIC_MOVE,
        )
    }

    fun write(runtimeRoot: Path, profile: ResolvedRuntimeProfile) {
        val config = runtimeRoot.resolve(".local/share/shadPS4/config.json")
        Files.createDirectories(config.parent)
        var document = if (Files.isRegularFile(config)) {
            ShadPs4JsonCodec.parse(Files.readAllBytes(config).decodeToString())
        } else {
            ShadPs4JsonCodec.empty()
        }
        document = document.mergeUnknown(profile.unknownShadPs4)
        profile.settings.values
            .filter { it.spec.section != "Box64" && it.spec.section != ACCOUNT_SECTION && it.value != null }
            .sortedBy { it.spec.nativeKey }
            .forEach { setting ->
                val value = requireNotNull(setting.value)
                val nativeValue = if (setting.spec.nativeEnumOrdinal) {
                    val choice = (value as? JsonPrimitive)?.content
                    val ordinal = setting.spec.choices.indexOf(choice)
                    require(ordinal >= 0) { "Invalid enum value for ${setting.spec.id}" }
                    JsonPrimitive(ordinal)
                } else {
                    value
                }
                document = document.set(
                    setting.spec.section,
                    setting.spec.nativeKey.substringAfter('.'),
                    nativeValue,
                )
            }
        val temporary = config.resolveSibling("${config.fileName}.tmp")
        Files.newBufferedWriter(temporary).use { it.write(document.render()) }
        try {
            Files.move(
                temporary,
                config,
                StandardCopyOption.REPLACE_EXISTING,
                StandardCopyOption.ATOMIC_MOVE,
            )
        } catch (_: AtomicMoveNotSupportedException) {
            Files.move(temporary, config, StandardCopyOption.REPLACE_EXISTING)
        } finally {
            Files.deleteIfExists(temporary)
        }
        val account = profile.settings.values.filter { it.spec.section == ACCOUNT_SECTION }
            .associate { it.spec.nativeKey.substringAfter('.') to (it.value as? JsonPrimitive)?.content.orEmpty() }
        if (account.isNotEmpty()) {
            writeShadNetAccount(
                runtimeRoot,
                account["shadnet_npid"].orEmpty().trim(),
                account["shadnet_password"].orEmpty(),
            )
        }
    }

    private const val ACCOUNT_SECTION = "Account"
    private const val PRIMARY_USER_ID = 1000

    /**
     * Stores the ShadNet Online ID and password of the first player in shadPS4's users.json,
     * which the NP handler reads to sign in. Other users and unknown fields are kept.
     */
    fun writeShadNetAccount(runtimeRoot: Path, npid: String, password: String) {
        val path = runtimeRoot.resolve(".local/share/shadPS4/users.json")
        Files.createDirectories(path.parent)
        val root = if (Files.isRegularFile(path)) {
            runCatching {
                json.parseToJsonElement(Files.readAllBytes(path).decodeToString()).jsonObject
            }.getOrDefault(JsonObject(emptyMap()))
        } else {
            JsonObject(emptyMap())
        }
        val users = root["Users"]?.jsonObject ?: JsonObject(emptyMap())
        val existing = (users["user"] as? JsonArray)?.map { it.jsonObject } ?: defaultUsers()
        val primaryPresent = existing.any { it["user_id"]?.jsonPrimitive?.intOrNull == PRIMARY_USER_ID }
        val list = (if (primaryPresent) existing else defaultUsers().take(1) + existing).map { user ->
            if (user["user_id"]?.jsonPrimitive?.intOrNull != PRIMARY_USER_ID) return@map user
            buildJsonObject {
                user.forEach(::put)
                put("shadnet_npid", npid)
                put("shadnet_password", if (npid.isEmpty()) "" else password)
                put("shadnet_enabled", npid.isNotEmpty() && password.isNotEmpty())
            }
        }
        val updated = buildJsonObject {
            root.forEach(::put)
            put(
                "Users",
                buildJsonObject {
                    users.forEach(::put)
                    put("user", JsonArray(list))
                },
            )
        }
        val temporary = path.resolveSibling("${path.fileName}.tmp")
        Files.newBufferedWriter(temporary).use { it.write(json.encodeToString(updated)) }
        try {
            Files.move(temporary, path, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
        } catch (_: AtomicMoveNotSupportedException) {
            Files.move(temporary, path, StandardCopyOption.REPLACE_EXISTING)
        } finally {
            Files.deleteIfExists(temporary)
        }
    }

    // Mirrors UserManager::CreateDefaultUsers() so a fresh users.json keeps four local players.
    private fun defaultUsers(): List<JsonObject> = (0 until 4).map { index ->
        buildJsonObject {
            put("user_id", PRIMARY_USER_ID + index)
            put("user_name", if (index == 0) "shadPS4" else "shadPS4-${index + 1}")
            put("user_color", index + 1)
            put("player_index", index + 1)
        }
    }
}
