# Melissa GPU Bridge

Ponte local de processamento entre o Termux e o aplicativo Android Melissa GPU Bridge.

## Arquitetura

- **Termux:** cliente leve. Envia comandos e arquivos para o aplicativo; não inicializa Vulkan nem executa FFmpeg.
- **App Android:** mantém um serviço em primeiro plano, recebe tarefas somente por loopback (\`127.0.0.1\`), executa Vulkan/FFmpeg e devolve o resultado.
- **Núcleo nativo:** C++17 + Vulkan + FFmpeg dentro do processo do aplicativo.
- **Autenticação:** token aleatório de 256 bits gerado pelo app. O CLI guarda o token em \`~/.config/mgpu/token\` com permissão \`0600\`.
- **Transferência:** protocolo binário versionado, com limites de tamanho e comandos allow-listed. Nenhum comando shell arbitrário é aceito.

O serviço escuta somente em \`127.0.0.1:43821\`; não expõe uma interface de rede externa.

## Instalar

1. Baixe o artefato **melissa-gpu-bridge-ffmpeg-vulkan-debug** para instalar o APK.
2. Baixe o artefato **melissa-gpu-bridge-termux** e extraia o ZIP no Termux.
3. Instale o cliente:

   \`\`\`bash
   bash install.sh
   \`\`\`

4. Abra o aplicativo Melissa GPU Bridge. Ele inicia o serviço em primeiro plano e mostra um token de pareamento. Toque no cartão do token para copiá-lo.
5. No Termux, cole o token:

   \`\`\`bash
   mgpu pair COLE_O_TOKEN_AQUI
   \`\`\`

O token é salvo localmente em \`~/.config/mgpu/token\`. Não é necessário instalar \`vulkan-loader-android\` no Termux: somente o processo Android do aplicativo acessa Vulkan.

## Comandos

\`\`\`bash
mgpu info
mgpu devices
mgpu test
mgpu test 1048576
mgpu test 1048576 --json
mgpu bench
mgpu resize-video entrada.mp4 saida.mp4 720
\`\`\`

- \`info\` / \`devices\`: solicita ao app as informações Vulkan.
- \`test [quantidade]\`: solicita ao app o teste Compute Shader, de 1 a 1.048.576 elementos.
- \`bench\`: solicita ao app os presets 256, 4K, 64K, 256K e 1M.
- \`resize-video ENTRADA SAÍDA [ALTURA]\`: envia o vídeo ao app, que executa o pipeline FFmpeg + Vulkan e devolve o MP4. A altura padrão é 480; valores pares de 144 a 2160 são aceitos.
- \`--json\`: retorna o status e a mensagem em JSON.

O limite atual de transferência de entrada e saída é 1 GiB por arquivo. O serviço processa uma tarefa por vez para evitar concorrência no pipeline FFmpeg.

## Serviço em segundo plano

O serviço é iniciado quando o aplicativo é aberto e mantém uma notificação persistente enquanto está ativo. Fechar a tela do app não encerra o serviço. Se o Android encerrar o processo ou o usuário forçar a parada do aplicativo, abra o app novamente antes de enviar novas tarefas.

## Testes de host

\`\`\`bash
cmake -S termux -B build/cli-host -DBUILD_TESTING=ON
cmake --build build/cli-host --parallel
ctest --test-dir build/cli-host --output-on-failure
\`\`\`

O GitHub Actions compila o APK e os clientes Termux para ARMv7 e ARM64.

## Segurança e limitações

- O servidor aceita somente conexões locais em loopback.
- O token é comparado antes de qualquer operação.
- Somente as operações \`info\`, \`test\`, \`bench\` e \`resize-video\` são aceitas.
- O serviço não executa comandos de shell recebidos do Termux.
- O processamento de vídeo usa a implementação FFmpeg já incluída no app; o Termux apenas transfere o arquivo e recebe o resultado.
