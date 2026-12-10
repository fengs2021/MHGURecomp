import os
p='/mnt/e/Game/Windows-MHGURecomp/mhgurecomp.ini'
print('exists', os.path.exists(p), os.path.getsize(p))
s=open(p,encoding='utf-8',errors='ignore').read()
i=s.find('[Save Sync]')
print('idx', i)
if i>=0:
    j=s.find(chr(10)+'[', i+1)
    print('next section at', j)
    new = s[:i] + '[Save Sync]' + chr(10) + 'WebDAV = 0' + chr(10) + 'WebDAVUrl = ' + chr(10) + 'WebDAVUser = ' + chr(10) + 'WebDAVPass = ' + chr(10) + (s[j+1:] if j>=0 else '')
    open(p,'w',encoding='utf-8').write(new)
    print('wrote', len(new))
s2=open(p,encoding='utf-8',errors='ignore').read()
i2=s2.find('[Save Sync]')
print('after:', repr(s2[i2:i2+80]))
