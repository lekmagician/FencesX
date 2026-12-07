# FencesX

Organizador leve da Área de Trabalho do Windows: agrupe ícones em **cercas** (painéis) redimensionáveis, recolhíveis e com título.

Projeto original e independente, sem relação com nenhum produto comercial.

## Recursos

- Cercas na Área de Trabalho: mover (arraste o título), redimensionar (bordas), renomear (F2 ou menu), recolher/expandir (duplo clique no título ou seta).
- Arraste ícones da Área de Trabalho para uma cerca; arraste da cerca para a Área de Trabalho, Explorer ou outra cerca.
- Duplo clique abre o item; botão direito: abrir, mostrar no Explorer, mover para a Área de Trabalho, propriedades.
- Cerca pode exibir qualquer pasta ("Exibir outra pasta...").
- Fica na bandeja do sistema: nova cerca, mostrar/ocultar todas (ou duplo clique no ícone), iniciar com o Windows, sair.
- Layout salvo automaticamente e restaurado ao reiniciar (também se o Explorer reiniciar).

## Baixo consumo

- C++ / Win32 puro, executável único (~300 KB), sem .NET nem runtime extra.
- Zero polling: só reage a eventos do Windows (mouse, notificações de pasta). CPU em repouso: 0%.
- Poucos MB de RAM.

## Como funciona

Cada cerca é uma pasta em `%USERPROFILE%\FencesX\<nome>`. Soltar um ícone na cerca **move** o arquivo para essa pasta (com Ctrl+Z disponível no Explorer, sem sobrescrever nada). Excluir uma cerca pergunta se os itens voltam para a Área de Trabalho; arquivos nunca são apagados.

Configuração: `%APPDATA%\FencesX\fencesx.ini`.

## Download

Baixe `FencesX.exe` em [Releases](../../releases) (ou nos artefatos do GitHub Actions) e execute. Não precisa instalar.

## Compilar

Requer CMake e Visual Studio 2022 (ou MinGW-w64):

```
cmake -S . -B build
cmake --build build --config Release
```

## Licença

MIT
