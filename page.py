#!/usr/bin/env python3
# Joins page/ into one self-contained build/index.html
import base64,glob,os,re
os.chdir(os.path.dirname(os.path.abspath(__file__)));os.makedirs('build',exist_ok=True)
rd=lambda f:open('page/'+f,encoding='utf8').read()
s=rd('head.html')+rd('app.js')+"</script>\n</body>\n</html>\n"
for k in ('enc','obs','extra','pc'):s=s.replace(f'/*@{k}*/',rd(k+'.js'))
for f in glob.glob('page/parts/*.txt'):
    k='/*@'+os.path.basename(f)[:-4]+'*/';assert k in s,k;s=s.replace(k,open(f,encoding='utf8').read())
b=lambda f:base64.b64encode(open('fonts/'+f,'rb').read()).decode()
i=s.index('<link rel="stylesheet" href="https://fonts.');j=s.index('>',i)+1
s=s[:i]+"<style>@font-face{font-family:Inter;font-weight:100 900;src:url(data:font/woff2;base64,%s) format('woff2')}@font-face{font-family:'JetBrains Mono';font-weight:500;src:url(data:font/woff2;base64,%s) format('woff2')}</style>"%(b('Inter.woff2'),b('JetBrainsMono.woff2'))+s[j:]
k=s.rindex("(async()=>{\n  const d=await (window.claude");s=s[:k]+rd('quit.js')+s[k:]
left=re.findall(r'/\*@\w+\*/',s);assert not left,left
open('build/index.html','w',encoding='utf8').write(s);open('build/page.js','w',encoding='utf8').write(re.findall(r'<script>\n(.*?)</script>',s,re.S)[-1])
