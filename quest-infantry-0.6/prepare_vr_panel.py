from pathlib import Path
import ctypes as ct
import struct

def prepare_fonts(path):
    # Use the PC menu's CreateFont parameters and antialiasing. Only glyph masks
    # go on the device. Draw widget labels and changing numbers at runtime.
    gdi, user = ct.windll.gdi32, ct.windll.user32
    ptr, integer, wide = ct.c_void_p, ct.c_int, ct.c_wchar_p
    def api(lib, name, result, *args):
        fn = getattr(lib, name)
        fn.restype, fn.argtypes = result, list(args)
        return fn
    make_dc = api(gdi, 'CreateCompatibleDC', ptr, ptr)
    make_dib = api(gdi, 'CreateDIBSection',ptr,ptr,ptr,integer,ct.POINTER(ptr),ptr,integer)
    make_font = api(gdi,'CreateFontW',ptr,*([integer]*13),wide)
    select = api(gdi,'SelectObject',ptr,ptr,ptr)
    delete = api(gdi,'DeleteObject',integer,ptr)
    extent = api(gdi,'GetTextExtentPoint32W',integer,ptr,wide,integer,ptr)
    draw = api(user,'DrawTextW',integer,ptr,wide,integer,ptr,integer)
    dc = make_dc(None)
    bits = ptr()
    header = struct.pack('<IiiHHIIiiII',40,64,-48,1,32,0,0,0,0,0,0)
    dib = make_dib(dc,ct.create_string_buffer(header),0,ct.byref(bits),None,0)
    if not dib or not bits.value: raise OSError('Creating PCVR glyph canvas')
    old_bitmap = select(dc,dib)
    api(gdi,'SetBkMode',integer,ptr,integer)(dc,1)
    api(gdi,'SetTextColor',integer,ptr,integer)(dc,0xffffff)
    data = bytearray(b'BFG1')
    for size,weight in [(18,400),(22,500),(32,600)]:
        font=make_font(-size,0,0,0,weight,0,0,0,1,0,0,4,0,'Segoe UI')
        if not font: raise OSError('Creating PCVR font')
        original=select(dc,font)
        for code in range(32,127):
            ch=chr(code)
            metrics=(ct.c_long*2)()
            if not extent(dc,ch,1,metrics): raise OSError('Measuring PCVR text')
            advance=metrics[0]
            if not 0<advance<62: raise ValueError('Invalid glyph width')
            ct.memset(bits,0,64*48*4)
            rect=(ct.c_long*4)(1,0,64,48)
            draw(dc,ch,1,rect,0x20|0x800)
            gdi.GdiFlush()
            pixels=ct.string_at(bits,64*48*4)[::4]
            data.append(advance)
            for y in range(36): data.extend(pixels[y*64:y*64+advance+2])
        select(dc,original)
        delete(font)
    select(dc,old_bitmap)
    delete(dib)
    api(gdi,'DeleteDC',integer,ptr)(dc)
    path.parent.mkdir(exist_ok=True,parents=True)
    path.write_bytes(data)


