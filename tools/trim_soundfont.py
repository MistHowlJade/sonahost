#!/usr/bin/env python3
"""把完整 GM SoundFont 裁剪成声宿内置精简音色库。

只保留指定 (bank, preset)，重建 pdta 索引并只拷贝被引用的采样数据。
用法: trim_soundfont.py <输入.sf2> <输出.sf2> [bank:preset,bank:preset,...]
默认保留: 钢琴0 弦乐48 Pad89 超锯齿81 贝斯38 竖琴46 鼓组128:0
"""
import struct, sys

def parse_chunks(data, start, end):
    chunks = []
    pos = start
    while pos + 8 <= end:
        cid = data[pos:pos+4].decode('latin1')
        size = struct.unpack_from('<I', data, pos+4)[0]
        chunks.append((cid, pos+8, size))
        pos += 8 + size + (size & 1)
    return chunks

def find_list(data, chunks, list_type):
    for cid, off, size in chunks:
        if cid == 'LIST' and data[off:off+4].decode('latin1') == list_type:
            return parse_chunks(data, off+4, off+size)
    raise ValueError(f'找不到 LIST {list_type}')

def records(data, chunk, rec_size):
    cid, off, size = chunk
    return [bytearray(data[off+i*rec_size:off+(i+1)*rec_size])
            for i in range(size // rec_size)]

def main():
    src, dst = sys.argv[1], sys.argv[2]
    keep_spec = sys.argv[3] if len(sys.argv) > 3 else '0:0,0:48,0:89,0:81,0:38,0:46,128:0'
    keep = set()
    for part in keep_spec.split(','):
        b, p = part.split(':'); keep.add((int(b), int(p)))

    data = open(src, 'rb').read()
    assert data[:4] == b'RIFF' and data[8:12] == b'sfbk'
    top = parse_chunks(data, 12, len(data))
    info_chunks = find_list(data, top, 'INFO')
    sdta_chunks = find_list(data, top, 'sdta')
    pdta_chunks = find_list(data, top, 'pdta')
    pdta = {cid: (cid, off, size) for cid, off, size in pdta_chunks}
    smpl = next(c for c in sdta_chunks if c[0] == 'smpl')
    smpl_off, smpl_size = smpl[1], smpl[2]

    phdr = records(data, pdta['phdr'], 38)   # name20 preset bank bagNdx library genre morphology
    pbag = records(data, pdta['pbag'], 4)    # genNdx modNdx
    pmod = records(data, pdta['pmod'], 10)
    pgen = records(data, pdta['pgen'], 4)    # oper amount
    inst = records(data, pdta['inst'], 22)   # name20 bagNdx
    ibag = records(data, pdta['ibag'], 4)
    imod = records(data, pdta['imod'], 10)
    igen = records(data, pdta['igen'], 4)
    shdr = records(data, pdta['shdr'], 46)   # name20 start end startloop endloop rate pitch corr link type

    def u16(rec, off): return struct.unpack_from('<H', rec, off)[0]
    def set_u16(rec, off, v): struct.pack_into('<H', rec, off, v)

    # 选 preset（最后一个是终端记录）
    sel_presets = [i for i in range(len(phdr)-1)
                   if (u16(phdr[i], 22), u16(phdr[i], 20)) in keep]
    found = {(u16(phdr[i],22), u16(phdr[i],20)) for i in sel_presets}
    missing = keep - found
    if missing:
        print(f'警告: 音色库里没有 {sorted(missing)}', file=sys.stderr)

    # 收集 preset 引用的 instrument（pgen oper 41）
    sel_insts = []
    preset_bags = {}   # preset idx -> [(pbag idx, [pgen...], [pmod...])]
    for pi in sel_presets:
        bag_start, bag_end = u16(phdr[pi], 24), u16(phdr[pi+1], 24)
        bags = []
        for bi in range(bag_start, bag_end):
            gen_start = u16(pbag[bi], 0)
            gen_end = u16(pbag[bi+1], 0) if bi+1 < len(pbag) else len(pgen)
            mod_start = u16(pbag[bi], 2)
            mod_end = u16(pbag[bi+1], 2) if bi+1 < len(pbag) else len(pmod)
            gens = [bytearray(pgen[g]) for g in range(gen_start, gen_end)]
            mods = [bytearray(pmod[m]) for m in range(mod_start, mod_end)]
            for g in gens:
                if u16(g, 0) == 41:  # instrument
                    ii = u16(g, 2)
                    if ii not in sel_insts:
                        sel_insts.append(ii)
            bags.append((gens, mods))
        preset_bags[pi] = bags
    inst_remap = {old: new for new, old in enumerate(sel_insts)}

    # 收集 instrument 引用的 sample（igen oper 53），含左右声道 link
    sel_samples = []
    inst_bags = {}
    for ii in sel_insts:
        bag_start, bag_end = u16(inst[ii], 20), u16(inst[ii+1], 20)
        bags = []
        for bi in range(bag_start, bag_end):
            gen_start = u16(ibag[bi], 0)
            gen_end = u16(ibag[bi+1], 0) if bi+1 < len(ibag) else len(igen)
            mod_start = u16(ibag[bi], 2)
            mod_end = u16(ibag[bi+1], 2) if bi+1 < len(ibag) else len(imod)
            gens = [bytearray(igen[g]) for g in range(gen_start, gen_end)]
            mods = [bytearray(imod[m]) for m in range(mod_start, mod_end)]
            for g in gens:
                if u16(g, 0) == 53:  # sampleID
                    si = u16(g, 2)
                    if si not in sel_samples:
                        sel_samples.append(si)
            bags.append((gens, mods))
        inst_bags[ii] = bags
    # 立体声 link 指向的样本也要保留
    extra = []
    for si in sel_samples:
        link = u16(shdr[si], 42)
        stype = u16(shdr[si], 44)
        if stype in (2, 4, 8) and link < len(shdr)-1 and link not in sel_samples and link not in extra:
            extra.append(link)
    sel_samples += extra
    sample_remap = {old: new for new, old in enumerate(sel_samples)}

    # 重建采样数据：每段后补 46 个零采样（SF2 规范要求）
    new_smpl = bytearray()
    new_shdr = []
    for si in sel_samples:
        rec = bytearray(shdr[si])
        start, end = struct.unpack_from('<II', rec, 20)
        ls, le = struct.unpack_from('<II', rec, 28)
        raw = data[smpl_off+start*2: smpl_off+end*2]
        new_start = len(new_smpl)//2
        new_smpl += raw
        new_smpl += b'\x00' * (46*2)
        struct.pack_into('<II', rec, 20, new_start, new_start + (end-start))
        struct.pack_into('<II', rec, 28, new_start + (ls-start), new_start + (le-start))
        link = u16(rec, 42)
        if u16(rec, 44) in (2, 4, 8) and link in sample_remap:
            set_u16(rec, 42, sample_remap[link])
        new_shdr.append(rec)
    # 终端 shdr
    term = bytearray(shdr[-1])
    struct.pack_into('<IIII', term, 20, len(new_smpl)//2, len(new_smpl)//2, len(new_smpl)//2, len(new_smpl)//2)
    new_shdr.append(term)

    # 重建 pdta
    new_phdr, new_pbag, new_pmod, new_pgen = [], [], [], []
    for pi in sel_presets:
        rec = bytearray(phdr[pi])
        set_u16(rec, 24, len(new_pbag))
        new_phdr.append(rec)
        for gens, mods in preset_bags[pi]:
            bag = bytearray(4)
            set_u16(bag, 0, len(new_pgen)); set_u16(bag, 2, len(new_pmod))
            new_pbag.append(bag)
            for g in gens:
                if u16(g, 0) == 41:
                    set_u16(g, 2, inst_remap[u16(g, 2)])
                new_pgen.append(g)
            new_pmod.extend(mods)
    # 终端 preset + bag
    term = bytearray(phdr[-1]); set_u16(term, 24, len(new_pbag)); new_phdr.append(term)
    bag = bytearray(4); set_u16(bag, 0, len(new_pgen)); set_u16(bag, 2, len(new_pmod)); new_pbag.append(bag)
    new_pmod.append(bytearray(pmod[-1])); new_pgen.append(bytearray(pgen[-1]))

    new_inst, new_ibag, new_imod, new_igen = [], [], [], []
    for ii in sel_insts:
        rec = bytearray(inst[ii])
        set_u16(rec, 20, len(new_ibag))
        new_inst.append(rec)
        for gens, mods in inst_bags[ii]:
            bag = bytearray(4)
            set_u16(bag, 0, len(new_igen)); set_u16(bag, 2, len(new_imod))
            new_ibag.append(bag)
            for g in gens:
                if u16(g, 0) == 53:
                    set_u16(g, 2, sample_remap[u16(g, 2)])
                new_igen.append(g)
            new_imod.extend(mods)
    term = bytearray(inst[-1]); set_u16(term, 20, len(new_ibag)); new_inst.append(term)
    bag = bytearray(4); set_u16(bag, 0, len(new_igen)); set_u16(bag, 2, len(new_imod)); new_ibag.append(bag)
    new_imod.append(bytearray(imod[-1])); new_igen.append(bytearray(igen[-1]))

    def chunk(cid, payload):
        pad = b'\x00' if len(payload) & 1 else b''
        return cid.encode() + struct.pack('<I', len(payload)) + payload + pad
    def list_chunk(ltype, payload):
        return chunk('LIST', ltype.encode() + payload)

    # INFO：保留原样，改名
    info_payload = b''
    for cid, off, size in info_chunks:
        if cid == 'INAM':
            info_payload += chunk('INAM', b'Sonahost Built-in Soundbank\x00')
        elif cid == 'ICMT':
            info_payload += chunk('ICMT', b'Trimmed from FluidR3 GM (MIT, Frank Wen) for Sonahost.\x00')
        else:
            info_payload += chunk(cid, data[off:off+size])

    pdta_payload = b''.join([
        chunk('phdr', b''.join(new_phdr)),
        chunk('pbag', b''.join(new_pbag)),
        chunk('pmod', b''.join(new_pmod)),
        chunk('pgen', b''.join(new_pgen)),
        chunk('inst', b''.join(new_inst)),
        chunk('ibag', b''.join(new_ibag)),
        chunk('imod', b''.join(new_imod)),
        chunk('igen', b''.join(new_igen)),
        chunk('shdr', b''.join(new_shdr)),
    ])
    body = (b'sfbk' + list_chunk('INFO', info_payload)
            + list_chunk('sdta', chunk('smpl', bytes(new_smpl)))
            + list_chunk('pdta', pdta_payload))
    out = b'RIFF' + struct.pack('<I', len(body)) + body
    open(dst, 'wb').write(out)
    print(f'presets={len(sel_presets)} instruments={len(sel_insts)} samples={len(sel_samples)}')
    print(f'{src}: {len(data)/1048576:.1f} MB -> {dst}: {len(out)/1048576:.1f} MB')

if __name__ == '__main__':
    main()
