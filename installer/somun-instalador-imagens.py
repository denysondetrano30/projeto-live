"""somun (14/12/2026): imagens do instalador no desenho B ("todo escuro", escolhido por ela).
Gera, para cada instalador (completo, live, tela):
  installer/imagens/lado-<tipo>.bmp  - faixa da esquerda das telas de boas-vindas e de fim (164x314, em 2x)
  installer/imagens/topo-<tipo>.bmp  - imagem do topo da tela "instalando" (150x57, em 2x)
e o ícone installer/somun-tela.ico (o "tela." para o instalador só do somun tela).
O NSIS só aceita BMP de 24 bits. Rodar da raiz do repositório: python3 installer/somun-instalador-imagens.py"""
import os

from PIL import Image, ImageDraw, ImageFont

FONTES = "plugins/projeto-live/data/fonts/"
PRETO = "#141414"
PAINEL = "#1C1C1C"
VERMELHO = "#E5483B"


def fonte(nome, tam):
    return ImageFont.truetype(FONTES + nome, tam)


def icone(palavra, t):
    """O quadrado da família somun (igual ao somun-icone-live.py), com a palavra e o ponto vermelho."""
    esc = 4
    g = t * esc
    img = Image.new("RGBA", (g, g), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    raio = int(g * 0.22)
    borda = max(esc, int(g * 0.02))
    d.rounded_rectangle([0, 0, g - 1, g - 1], raio, fill="#3A3A3A")
    d.rounded_rectangle([borda, borda, g - 1 - borda, g - 1 - borda], raio - borda, fill="#232323")
    f = fonte("Outfit-ExtraBold.ttf", int(g * 0.34))
    caixa = d.textbbox((0, 0), palavra, font=f)
    larg = caixa[2] - caixa[0]
    alt = caixa[3] - caixa[1]
    ponto = int(g * 0.075)
    total = larg + int(g * 0.03) + ponto
    x = (g - total) // 2 - caixa[0]
    y = (g - alt) // 2 - caixa[1]
    d.text((x, y), palavra, font=f, fill="#FFFFFF")
    px = x + caixa[0] + larg + int(g * 0.03)
    py = y + caixa[3] - ponto
    d.ellipse([px, py, px + ponto, py + ponto], fill=VERMELHO)
    return img.resize((t, t), Image.LANCZOS)


def logo(d, cx, y, tam):
    """som (fino) + un (grosso) + ponto vermelho, centrado em cx."""
    fino = fonte("Outfit-ExtraLight.ttf", tam)
    grosso = fonte("Outfit-ExtraBold.ttf", tam)
    l1 = d.textlength("som", font=fino)
    l2 = d.textlength("un", font=grosso)
    l3 = d.textlength(".", font=grosso)
    x = cx - (l1 + l2 + l3) / 2
    d.text((x, y), "som", font=fino, fill="#FFFFFF")
    d.text((x + l1, y), "un", font=grosso, fill="#FFFFFF")
    d.text((x + l1 + l2, y), ".", font=grosso, fill=VERMELHO)


def lado(palavras, saida):
    e = 2
    w, h = 164 * e, 314 * e
    img = Image.new("RGB", (w, h), PAINEL)
    d = ImageDraw.Draw(img)
    d.line([(w - 1, 0), (w - 1, h)], fill="#2A2A2A", width=e)
    t = 84 * e
    vao = 14 * e
    total = len(palavras) * t + (len(palavras) - 1) * vao
    y = (h - 60 * e - total) // 2
    for p in palavras:
        ic = icone(p, t)
        img.paste(ic, ((w - t) // 2, y), ic)
        y += t + vao
    logo(d, w / 2, h - 62 * e, 22 * e)
    f = fonte("Outfit-Regular.ttf", 9 * e)
    frase = "tudo que ecoa em unidade."
    d.text(((w - d.textlength(frase, font=f)) / 2, h - 30 * e), frase, font=f, fill="#8C8C8C")
    img.save(saida)


def topo(palavras, saida):
    e = 2
    w, h = 150 * e, 57 * e
    img = Image.new("RGB", (w, h), PAINEL)
    t = 38 * e
    x = 10 * e
    for p in palavras:
        ic = icone(p, t)
        img.paste(ic, (x, (h - t) // 2), ic)
        x += t + 8 * e
    img.save(saida)


os.makedirs("installer/imagens", exist_ok=True)
for tipo, palavras in {"completo": ["live", "tela"], "live": ["live"], "tela": ["tela"]}.items():
    lado(palavras, f"installer/imagens/lado-{tipo}.bmp")
    topo(palavras, f"installer/imagens/topo-{tipo}.bmp")

tamanhos = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
icone("tela", 256).save("installer/somun-tela.ico", sizes=tamanhos)
print("ok")
