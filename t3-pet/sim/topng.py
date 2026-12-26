import struct,zlib,glob
def png(path,w,h,rows):
    def chunk(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    raw=b''.join(b'\0'+bytes(r) for r in rows)
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,6))+chunk(b'IEND',b''))
files=sorted(glob.glob('*.raw')); cols=5; gap=12
n=len(files); W=cols*360+(cols+1)*gap; H=((n+cols-1)//cols)*(360+gap)+gap
sheet=[bytearray(b'\xff'*W*3) for _ in range(H)]
for k,f in enumerate(files):
    d=open(f,'rb').read(); ox=gap+(k%cols)*(360+gap); oy=gap+(k//cols)*(360+gap)
    for y in range(360):
        for x in range(360):
            v=d[2*(y*360+x)]|d[2*(y*360+x)+1]<<8
            c=(((v>>11)&31)*255//31,((v>>5)&63)*255//63,(v&31)*255//31)
            r2=(x-179.5)**2+(y-179.5)**2
            if r2>180**2: c=(255,255,255) if r2>181**2 else (0,0,0)
            sheet[oy+y][3*(ox+x):3*(ox+x)+3]=bytes(c)
png('sheet.png',W,H,sheet); print(files)
