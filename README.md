# FencesX

Organizador leve da Área de Trabalho do Windows: agrupe ícones em **cercas** (painéis) redimensionáveis, recolhíveis e com título.

Projeto original e independente, sem relação com nenhum produto comercial.

## Recursos

- Visual moderno no estilo Windows 11: acrílico escuro com desfoque, cantos arredondados, borda fina e fonte Segoe UI Variable.
- Cercas na Área de Trabalho: mover (arraste o título), redimensionar (bordas), renomear (duplo clique no título), recolher/expandir (seta), remover (botão direito > Remover cerca).
- Arraste ícones da Área de Trabalho para uma cerca; arraste da cerca para a Área de Trabalho, Explorer ou outra cerca.
- Até 2 abas por cerca, cada uma com sua pasta: clique na aba para trocar; adicione ou remova pelo botão direito.
- Reorganize os ícones arrastando-os para outra posição dentro da cerca; a ordem é salva.
- Duplo clique abre o item; botão direito: abrir, mostrar no Explorer, mover para a Área de Trabalho, propriedades.
- Cerca pode exibir qualquer pasta ("Exibir outra pasta...").
- Fica na bandeja do sistema: nova cerca, mostrar/ocultar todas (ou duplo clique no ícone), iniciar com o Windows, sair.
- Layout salvo automaticamente e restaurado ao reiniciar (também se o Explorer reiniciar).

## Baixo consumo

- C++ / Win32 + Direct2D, executável único (~300 KB), sem .NET nem runtime extra.
- Zero polling: só reage a eventos do Windows (mouse, notificações de pasta). CPU em repouso: 0%.
- Poucos MB de RAM.

## Como funciona

Cada cerca é uma pasta em `%USERPROFILE%\FencesX\<nome>`. Soltar um ícone na cerca **move** o arquivo para essa pasta (com Ctrl+Z disponível no Explorer, sem sobrescrever nada). Excluir uma cerca pergunta se os itens voltam para a Área de Trabalho; arquivos nunca são apagados.

Configuração: `%APPDATA%\FencesX\fencesx.ini`.

## Instalar

Baixe **`FencesX-Setup.exe`** em [Releases](../../releases/latest) e execute. Instala só para o seu usuário (sem pedir administrador), cria atalho no Menu Iniciar e pode iniciar com o Windows. Desinstale por Configurações > Aplicativos (as pastas das cercas e seus arquivos são mantidos).

Prefere sem instalar? Baixe o `FencesX.exe` portátil.

## Atualizações

O FencesX verifica as Releases do GitHub ao iniciar e uma vez por dia. Quando há versão nova, aparece um aviso na bandeja: **nada é instalado sem você clicar** no aviso (ou em "Instalar atualização" no menu da bandeja) e confirmar. Também há "Verificar atualizações" no menu.

## Publicar uma nova versão

1. Altere a versão em `CMakeLists.txt` (`project(FencesX VERSION x.y.z ...)`) e faça push.
2. No GitHub, crie uma Release com a tag `vx.y.z`. O GitHub Actions compila e anexa `FencesX-Setup.exe` e `FencesX.exe`, e os usuários são avisados.

## Compilar

Requer CMake e Visual Studio 2022 (ou MinGW-w64):

```
cmake -S . -B build
cmake --build build --config Release
```

## Licença

MIT
