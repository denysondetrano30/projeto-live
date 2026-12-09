"""somun live (09/12/2026): gera o ícone "live." da família somun (quadrado #232323 com borda #3A3A3A,
"live" em Outfit 800 branca e o ponto vermelho #E5483B), igual ao "tela." do somun tela.
Saídas: frontend/cmake/windows/obs-studio.ico (o .exe e a barra de tarefas), frontend/forms/images/obs.png
(ícone das janelas e da bandeja) e installer/somun-live.ico (atalhos). Rodar da raiz do repositório."""
from PIL import Image, ImageDraw, ImageFont

FONTE = "plugins/projeto-live/data/fonts/Outfit-ExtraBold.ttf"


def icone(tam):
    esc = 4
    t = tam * esc
    img = Image.new("RGBA", (t, t), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    raio = int(t * 0.22)
    borda = max(esc, int(t * 0.02))
    d.rounded_rectangle([0, 0, t - 1, t - 1], raio, fill="#3A3A3A")
    d.rounded_rectangle([borda, borda, t - 1 - borda, t - 1 - borda], raio - borda, fill="#232323")
    fonte = ImageFont.truetype(FONTE, int(t * 0.34))
    texto = "live"
    caixa = d.textbbox((0, 0), texto, font=fonte)
    larg = caixa[2] - caixa[0]
    alt = caixa[3] - caixa[1]
    ponto = int(t * 0.075)
    total = larg + int(t * 0.03) + ponto
    x = (t - total) // 2 - caixa[0]
    y = (t - alt) // 2 - caixa[1]
    d.text((x, y), texto, font=fonte, fill="#FFFFFF")
    px = x + caixa[0] + larg + int(t * 0.03)
    py = y + caixa[3] - ponto
    d.ellipse([px, py, px + ponto, py + ponto], fill="#E5483B")
    return img.resize((tam, tam), Image.LANCZOS)


grande = icone(256)
tamanhos = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
grande.save("frontend/cmake/windows/obs-studio.ico", sizes=tamanhos)
grande.save("installer/somun-live.ico", sizes=tamanhos)
grande.save("frontend/forms/images/obs.png")
print("ok")
