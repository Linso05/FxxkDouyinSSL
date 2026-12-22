package com.fxxkdouyinssl.hook

import android.annotation.SuppressLint
import android.os.Process
import com.fxxkdouyinssl.PrefsKeys
import com.highcapable.yukihookapi.annotation.xposed.YukiHookXposed82Entry
import com.highcapable.yukihookapi.hook.factory.encase
import com.highcapable.yukihookapi.hook.log.YLog
import com.highcapable.yukihookapi.hook.param.PackageParam
import com.highcapable.yukihookapi.hook.xposed.YukiHookXposedModule
import de.robv.android.xposed.XC_MethodHook
import de.robv.android.xposed.XposedBridge
import java.net.Socket
import java.security.SecureRandom
import java.security.cert.X509Certificate
import javax.net.ssl.KeyManager
import javax.net.ssl.SSLEngine
import javax.net.ssl.TrustManager
import javax.net.ssl.X509ExtendedTrustManager

@YukiHookXposed82Entry
class HookEntry : YukiHookXposedModule {

    companion object {
        @JvmStatic
        external fun nativeInit(verboseLog: Boolean)

        @Volatile
        private var nativeLoaded = false
    }

    override fun onHook() = encase {
        loadApp(excludeSelf = true) {
            val enableNative = preferences.getBoolean(PrefsKeys.ENABLE_NATIVE_HOOK, true)
            val enableJava = preferences.getBoolean(PrefsKeys.ENABLE_JAVA_FALLBACK, false)
            val verbose = preferences.getBoolean(PrefsKeys.ENABLE_VERBOSE_LOG, false)

            if (enableNative) {
                loadNativeBypass(module.sourceDir, verbose)
            }

            if (enableJava) {
                hookJavaLayerSsl()
            }
        }
    }

    @SuppressLint("UnsafeDynamicallyLoadedCode")
    private fun loadNativeBypass(moduleApkPath: String, verbose: Boolean) {
        if (nativeLoaded) return
        val abi = if (Process.is64Bit()) "arm64-v8a" else "armeabi-v7a"
        try {
            System.load("$moduleApkPath!/lib/$abi/libshadowhook.so")
            System.load("$moduleApkPath!/lib/$abi/libcronet_bypass.so")
            nativeInit(verbose)
            nativeLoaded = true
            YLog.info("FxxkDouyinSSL native hook loaded ($abi), pid=${Process.myPid()}")
        } catch (t: Throwable) {
            YLog.error("Failed to load native hook ($abi): ${t.message}", t)
        }
    }

    private fun PackageParam.hookJavaLayerSsl() {
        val cl = hostClassLoader ?: return

        runCatching {
            val cls = Class.forName("com.android.org.conscrypt.TrustManagerImpl", false, cl)
            cls.declaredMethods.filter { it.name == "checkTrustedRecursive" }.forEach { m ->
                XposedBridge.hookMethod(m, object : XC_MethodHook() {
                    override fun beforeHookedMethod(param: MethodHookParam) {
                        param.result = emptyList<X509Certificate>()
                    }
                })
            }
        }

        runCatching {
            val cls = Class.forName("javax.net.ssl.SSLContext", false, cl)
            val m = cls.getDeclaredMethod(
                "init",
                Array<KeyManager>::class.java,
                Array<TrustManager>::class.java,
                SecureRandom::class.java,
            )
            XposedBridge.hookMethod(m, object : XC_MethodHook() {
                override fun beforeHookedMethod(param: MethodHookParam) {
                    val trustAll = arrayOf<TrustManager>(object : X509ExtendedTrustManager() {
                        override fun checkClientTrusted(chain: Array<out X509Certificate>?, authType: String?) = Unit
                        override fun checkServerTrusted(chain: Array<out X509Certificate>?, authType: String?) = Unit
                        override fun checkClientTrusted(chain: Array<out X509Certificate>?, authType: String?, socket: Socket?) = Unit
                        override fun checkServerTrusted(chain: Array<out X509Certificate>?, authType: String?, socket: Socket?) = Unit
                        override fun checkClientTrusted(chain: Array<out X509Certificate>?, authType: String?, engine: SSLEngine?) = Unit
                        override fun checkServerTrusted(chain: Array<out X509Certificate>?, authType: String?, engine: SSLEngine?) = Unit
                        override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()
                    })
                    param.args[1] = trustAll
                }
            })
        }

        runCatching {
            val cls = Class.forName("okhttp3.CertificatePinner", false, cl)
            cls.declaredMethods
                .filter { it.name == "check" || it.name == "check\$okhttp" }
                .forEach { m ->
                    XposedBridge.hookMethod(m, object : XC_MethodHook() {
                        override fun beforeHookedMethod(param: MethodHookParam) {
                            param.result = null
                        }
                    })
                }
        }
    }
}
