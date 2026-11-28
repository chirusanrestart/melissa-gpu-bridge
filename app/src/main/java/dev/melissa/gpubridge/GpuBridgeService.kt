package dev.melissa.gpubridge

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.IBinder
import android.os.ParcelFileDescriptor
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.UUID
import java.util.concurrent.Executors

class GpuBridgeService : Service() {
    private external fun nativeGpuInfo(): String
    private external fun nativeComputeTest(elementCount: Int): String
    private external fun nativeVideoResize(inputFd: Int, outputPath: String, targetHeight: Int): String

    companion object {
        const val PORT = 43821
        private const val CHANNEL_ID = "mgpu_bridge_service"
        private const val NOTIFICATION_ID = 43821
        private const val MAX_TOKEN_BYTES = 256
        private const val MAX_INPUT_BYTES = 1_073_741_824L
        private const val MAX_ELEMENTS = 1_048_576

        init { System.loadLibrary("mgpu") }

        fun getOrCreateToken(context: Context): String {
            val prefs = context.getSharedPreferences("bridge_auth", Context.MODE_PRIVATE)
            val existing = prefs.getString("token", null)
            if (!existing.isNullOrBlank()) return existing

            val bytes = ByteArray(32)
            SecureRandom().nextBytes(bytes)
            val token = bytes.joinToString("") { "%02x".format(it) }
            prefs.edit().putString("token", token).apply()
            return token
        }
    }

    @Volatile private var stopping = false
    @Volatile private var serverSocket: ServerSocket? = null
    private val workers = Executors.newSingleThreadExecutor()

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
        val notification = Notification.Builder(this, CHANNEL_ID)
            .setContentTitle("Melissa GPU Bridge ativo")
            .setContentText("Aguardando tarefas locais do Termux na porta $PORT")
            .setSmallIcon(android.R.drawable.stat_sys_upload_done)
            .setOngoing(true)
            .build()
        startForeground(NOTIFICATION_ID, notification)
        Thread({ acceptClients() }, "mgpu-bridge-accept").start()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int = START_STICKY

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        stopping = true
        try { serverSocket?.close() } catch (_: Throwable) {}
        workers.shutdownNow()
        super.onDestroy()
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val manager = getSystemService(NotificationManager::class.java)
            manager.createNotificationChannel(
                NotificationChannel(CHANNEL_ID, "Melissa GPU Bridge", NotificationManager.IMPORTANCE_LOW)
            )
        }
    }

    private fun acceptClients() {
        try {
            val server = ServerSocket(PORT, 8, InetAddress.getByName("127.0.0.1"))
            serverSocket = server
            while (!stopping) {
                val client = server.accept()
                client.tcpNoDelay = true
                client.soTimeout = 30 * 60 * 1000
                workers.execute {
                    client.use { socket ->
                        try {
                            handleClient(socket)
                        } catch (error: Throwable) {
                            try {
                                writeResponse(
                                    DataOutputStream(socket.getOutputStream()),
                                    false,
                                    error.message ?: error.javaClass.simpleName,
                                    null
                                )
                            } catch (_: Throwable) {}
                        }
                    }
                }
            }
        } catch (_: java.net.SocketException) {
            if (!stopping) stopSelf()
        } catch (_: Throwable) {
            if (!stopping) stopSelf()
        }
    }

    private fun handleClient(socket: Socket) {
        val input = DataInputStream(socket.getInputStream())
        val output = DataOutputStream(socket.getOutputStream())
        val magic = ByteArray(4)
        input.readFully(magic)
        require(magic.contentEquals(byteArrayOf(0x4d, 0x47, 0x50, 0x31))) { "Protocolo MGPU inválido." }

        val operation = input.readUnsignedByte()
        val tokenLength = input.readUnsignedShort()
        require(tokenLength in 1..MAX_TOKEN_BYTES) { "Token inválido." }
        val suppliedToken = ByteArray(tokenLength)
        input.readFully(suppliedToken)
        val expectedToken = getOrCreateToken(this).toByteArray(Charsets.UTF_8)
        require(MessageDigest.isEqual(suppliedToken, expectedToken)) { "Autenticação recusada. Confira o token com: mgpu pair TOKEN" }

        when (operation) {
            1 -> {
                val report = nativeGpuInfo()
                writeResponse(output, report.contains("Vulkan: disponível"), report, null)
            }
            2 -> {
                val count = input.readInt()
                require(count in 1..MAX_ELEMENTS) { "Quantidade deve ficar entre 1 e $MAX_ELEMENTS." }
                val report = nativeComputeTest(count)
                writeResponse(output, report.startsWith("COMPUTE: SUCESSO"), report, null)
            }
            3 -> {
                val presets = intArrayOf(256, 4096, 65536, 262144, 1048576)
                val report = StringBuilder()
                var success = true
                for (count in presets) {
                    report.append("=== ").append(count).append(" elementos ===\n")
                    val result = nativeComputeTest(count)
                    report.append(result).append("\n\n")
                    if (!result.startsWith("COMPUTE: SUCESSO")) {
                        success = false
                        break
                    }
                }
                writeResponse(output, success, report.toString(), null)
            }
            4 -> handleVideoResize(input, output)
            else -> throw IllegalArgumentException("Operação não suportada.")
        }
    }

    private fun handleVideoResize(input: DataInputStream, output: DataOutputStream) {
        val targetHeight = input.readInt()
        require(targetHeight in 144..2160 && targetHeight % 2 == 0) { "Altura de saída inválida." }
        val inputSize = input.readLong()
        require(inputSize in 1..MAX_INPUT_BYTES) { "Arquivo de entrada excede o limite de 1 GiB ou está vazio." }
        val nameLength = input.readUnsignedShort()
        require(nameLength in 1..255) { "Nome do arquivo inválido." }
        val nameBytes = ByteArray(nameLength)
        input.readFully(nameBytes)
        val originalName = String(nameBytes, Charsets.UTF_8)

        val jobDir = File(cacheDir, "bridge-jobs")
        if (!jobDir.exists()) require(jobDir.mkdirs()) { "Não foi possível criar a pasta temporária." }
        val id = UUID.randomUUID().toString()
        val inputFile = File(jobDir, "$id.input")
        val outputFile = File(jobDir, "$id.mp4")

        try {
            FileOutputStream(inputFile).use { fileOut ->
                val buffer = ByteArray(64 * 1024)
                var remaining = inputSize
                while (remaining > 0) {
                    val count = input.read(buffer, 0, minOf(buffer.size.toLong(), remaining).toInt())
                    if (count < 0) throw java.io.EOFException("Transferência do arquivo incompleta.")
                    fileOut.write(buffer, 0, count)
                    remaining -= count.toLong()
                }
                fileOut.fd.sync()
            }

            val descriptor = ParcelFileDescriptor.open(inputFile, ParcelFileDescriptor.MODE_READ_ONLY)
            val result = try {
                nativeVideoResize(descriptor.fd, outputFile.absolutePath, targetHeight)
            } finally {
                descriptor.close()
            }
            val outputSize = if (outputFile.isFile) outputFile.length() else 0L
            val success = result.startsWith("VIDEO BENCHMARK: CONCLUÍDO") &&
                outputSize in 1..MAX_INPUT_BYTES
            val message = if (outputSize > MAX_INPUT_BYTES) {
                "$originalName\n$result\nArquivo de saída excede o limite de 1 GiB."
            } else {
                "$originalName\n$result"
            }
            writeResponse(output, success, message, if (success) outputFile else null)
        } finally {
            inputFile.delete()
            outputFile.delete()
        }
    }

    private fun writeResponse(
        output: DataOutputStream,
        success: Boolean,
        message: String,
        outputFile: File?
    ) {
        val messageBytes = message.toByteArray(Charsets.UTF_8)
        output.write(byteArrayOf(0x4d, 0x47, 0x52, 0x31))
        output.writeByte(if (success) 1 else 0)
        output.writeInt(messageBytes.size)
        output.write(messageBytes)
        val outputSize = if (outputFile != null && outputFile.isFile) outputFile.length() else 0L
        output.writeLong(outputSize)
        if (outputSize > 0L) {
            FileInputStream(outputFile).use { it.copyTo(output, 64 * 1024) }
        }
        output.flush()
    }
}
