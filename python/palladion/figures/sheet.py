"""Many small pictures of a figure on one page, each with its words under it."""
import base64
import multiprocessing
import os
import sys
import zlib

import numpy as np

from . import draft

#: The signs from space to ~ in DejaVu Sans Mono (Bitstream Vera's licence), 8 by 16 pixels each, 4 bits a pixel.
_SIGNS = (
    'c-rllU2Ggz701u)&VJ17%<jBUO8v1LAtXfQok2Vyn%$K^AfXZu5-%XzJ5?TNX@NmPL~5|RAfZ-}(g6uUN`OgJVJK2OMrlGoW!EiAWQ5pF>(&(#$|hd5aiYp&$7vIPXgKHI{jj|oD;RhwxzcK8@60{-'
    '-rqg<f6g6%yX9`VTe{1y0iJx1OeMX>uhn|jBgJan#T|ADRV(d!stWrM_W)9Xw)g%+RSRSrr1c)pl#f-q>cTkALG3-lzBvzZ3;Q#-VJ|s5>VdIu+t^DX1IQi*%uZbb`<Z(b7d7fY*n*+A0EF^Q{+?9A'
    '=Xi}3dKkk2PF;am;DcD5hj4iw>n=hfK<6001$q!vLghsWm9O+1itx*;0OK15q-y9-S2Y;jF!bOrpaelZ9t6uUzMj!D5g+Z9U@Fk?enEBtp0MOq-4lIbY7yVPmZ57pz<&OG1<FBiGi^lc;{dA-fWx{G'
    'UKs~rH5mk}#7)<l><4Rn5VF~uy<+Z-{efMc$tBJ-VRf^AKsJS`TiOf#8HmjQe=mv5qZN=p^J$y?-|k2m=|au|(T7AKZ^?z63GpglszwAGDt2OeprkrEtJhGX4`prX_mMh`u0YD{b0arGj=t~f1qFu~'
    '#~m172;0OS5?BFwWItvQ`|*mps;`K?Jd?GRQeTa(X(Lxse{_#Yb0PM+Ci>?9j>c+=t=iNoUL$Taea8Nev%71KTKFHbx4YO62f>DX>RT4E57(OPbzoWtPoINs_J<*9Nflzxjo|NrA~T(2Zj;xNX533>'
    'aMVd0IQ<}Uik^IhO-;3P06&4>oI&<T2`%Uu$!oDsoAiGR`wuMuQ9L~J#fE-V^iu_FQwpunHEl@P4<81xS1rl=8Ng|n|2Bk|^9U?&5I33%v5!>-+Z$Opc?FcG*ED!=!w8lC>HzLX+<O%P@0BC#S~Ng8'
    '2uSY}F4-9U=Y&i3tlclxP$OnNI9t6ToP3M+dP%Y3u8uv?zN2yIny?}TXk@@@YRU8#_9gE3FJvKc5H;uB51)u!YqB4v7_odC_6;^q&OV8T(eGbI_Dl1So<I$OXR(_BE3L)rZT26(W<G)Y|DL~p7u);}'
    'ej0sy5>~&8?EBpmV;%Kd?1!}-?4L0>`$Nw)^qlDD(YJ{`UDHO^R!?-;$6eKWJn79r{xZPx=kdWj_u2ED{eCTcsqN3^kfmJicfvP9wsL&fk*Du-$nWW1d1b)v#M)VAW32!9GS$n|LpHUOr}G|^am&x#'
    'n<2j^_Np0oCjllym&Y{4j^V@y4QZpvR9LdM?FB0JM?n0?cK|;7W7ywsKf>yo>`8No*>=&WfPVk?e9rzDz%w@?<`nV1XzDZlF3Kzj)iprPX$QB@oonvd(D+LP^5yKl^ATUqq=HQ?ZE)7;a~|rwTZCWv'
    '=tmv)Z#$g*K&_#F<eS8PnKXy758lQ2v8c7!i}kej;81-Tk~OaFQiZc0+YxJ7iMdKi^d*;6RCZDs1dZ(JUa{kDoBiKhW@ALMFH?QWh~mDB)Kj?U;4H4;4A&fDAM=uhM-!z57+rv9O+~MI9j9P&_VEkQ'
    'w^2CA*>ismD89Y_Me7san3{e{XdGgdEzO}=+w%MJEq+ClZNFz7@3*rWvB&*yqK-#vpg4VQsQN~&CwpxF(wE?n?5TFjytlT~@AF#N-{SY6e{z+xSDc3a!8z{t7;CxTPoUxZJz}4tF)cg>*@sX0aO^za'
    '*TWgko-piSFIEFjvBEyRmdE^otv9l#d*aw;zjmp`{#B|^XT&<SW133&(vdgX?1kk6kX2@UNa94UqXWwh9|zO>5`00dy4zO2gto&6eTcYEeIE|I!YZ4wcIz6o%NQw5oa_A&Vj8OygWx)`PZ4|7=9&Rg'
    'r=M+_1I+I+2dSh?VWnH|JM2FSMSM1)G4?2SdS<q%_n4kBy{Fa)m9wwG<Rqk?d%O}}$!FM{-)zQ7n#&IMDU3<z_w|<FvvAt-`>pJ~W82to^Lv)7qM#q3P>PmLABE(@rz`L*`uow}0{mc?SWAySUkB+^'
    'U#=7TyfwsqwUuMG*sINTAnit%YUMfP_V;D>qoE>vATw-Aq&X<qNvE$8HHrp%pS9f*YcWJTiF!Yb+JW=;#hrQ1tI;<5k$rzc_KMeGUu@<%I4qXuh|3A1kNLfFyx)P56;S=WtJ=r~+fzH9qcpnMrwci+'
    't@jS<{Ry$D_xT;{)e?=l#lEBWImVvi1`ZOWnVbucEkI)7Yo*AAtO5D!5V^2Rj!7uq=R)Y@I;!r}w0QBg*L$9=RIkmR<qVkLi?~NqsL_$?B56HDFJjXvjJ3~W^D5@w<vG4qt+uU#^T?v<pQBf%f{g-<'
    'ZnpA!pV-3>H?3BFA77frX@%aAabI!vNuJ;1bcCrj)IOLMt5=!c3uV-OJTu6Zq<w@u9@*pg-r?*Icd?Hy{lUXL2Pn_MoCWio^$f9Rc@8p8k_IvM;Z+cqoECfG<RaxqJkL2p<G}e#OC_Ot)}{Vq^>jfu'
    'qL)Ce(V53#4n^z-&E7d^*xLP@Lb}iuqVN1%*?m5X&HXnHtP^*3*ks=nFca<ZP2n~Pc}E<Wqrq*yMZ~;a%_vPX!Y<zwda~b9Mmo3pzk9qM=~Wk4|2ccPaOdwfKNj3UiJ19J=U`RYJNsd+=W_l(7tHH6'
    'cY7{Oz1ET1O=HjO)i-<B{|i-jVAB'
)


def _signs():
    b = np.frombuffer(zlib.decompress(base64.b85decode("".join(_SIGNS))), np.uint8)
    return (np.stack([b >> 4, b & 15], 1).reshape(16, 95, 8) / 15.).transpose(1, 0, 2)


def write(picture, text, x, y, color=(235, 236, 238)):
    """Writes a line into a picture, from its left upper corner."""
    global _signs
    if callable(_signs):
        _signs = _signs()
    h, w = picture.shape[:2]
    for i, c in enumerate(str(text)):
        x0 = x + 8 * i
        if x0 < 0 or x0 + 8 > w or y < 0 or y + 16 > h:
            break
        a = _signs[min(max(ord(c) - 32, 0), 94)][..., None]
        at = picture[y:y + 16, x0:x0 + 8]
        at[:] = (at * (1 - a) + np.array(color) * a + .5).astype(np.uint8)


def page(pictures, words, columns, ground=(38, 40, 44)):
    """Pictures of one size in rows, each over its lines of words."""
    h, w = pictures[0].shape[:2]
    lines = max((len(t.split("\n")) for t in words), default=0)
    down, rows = h + 16 * lines + 4, -(-len(pictures) // columns)
    out = np.empty((rows * down, columns * w, 3), np.uint8)
    out[:] = ground
    for i, (p, t) in enumerate(zip(pictures, words)):
        y, x = i // columns * down, i % columns * w
        out[y:y + h, x:x + w] = p
        for k, line in enumerate(t.split("\n")):
            write(out, line[:w // 8], x + 3, y + h + 1 + 16 * k)
    return out


def shots(file, state, eyes, w, h, only=None, hidden=(), times=2, levels=1):
    """A picture for each moment of a state of the rig, `eyes` one for each or one for all."""
    n = state.n
    eyes = [eyes] * n if isinstance(eyes, draft.Eye) else eyes
    parts = []
    for name in [n for n in (file.skins.meshes if only is None else only) if n not in hidden]:
        way, part = file.drawn(name, levels)
        P = file.skins.points(name, state, "cage")
        seen = [((s := e.seen(p, w, h))[:, 0] > 0) & (s[:, 0] < w) & (s[:, 1] > 0) & (s[:, 1] < h) & (s[:, 2] > 0) for e, p in zip(eyes, P)]
        if np.array([s.any() for s in seen]).any():
            parts.append((part, way(P) if way else P))
    global _job
    _job = lambda i: draft.draw([(p, P[i]) for p, P in parts], eyes[i], w, h, times=times)  # noqa: E731
    workers = min(n, (os.cpu_count() or 2) - 1, 12)
    if workers < 3 or "fork" not in multiprocessing.get_all_start_methods():
        return [_job(i) for i in range(n)]
    if sys.platform == "darwin":  # Apple's arithmetic ends a copy of a process that has used it in threads, and a pool waits for that one's piece without end
        from concurrent.futures import ThreadPoolExecutor  # here: with it comes `queue`, a name that an author's own module may have

        with ThreadPoolExecutor(workers) as pool:
            return list(pool.map(_job, range(n)))
    with multiprocessing.get_context("fork").Pool(workers) as pool:
        return pool.map(_one, range(n), chunksize=1)


def _one(i):
    return _job(i)
