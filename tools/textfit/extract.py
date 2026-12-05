import re,sys,os,json
root=sys.argv[1]
out=[]
sample={'controller.name':'The cabin','name':'The cabin','store.name':'The cabin'}
def fill(s):
    return re.sub(r'\\\(([^()]*(\([^()]*\))?[^()]*)\)', lambda m: sample.get(m.group(1),'Xxxxxx'), s)
for dp,_,fs in os.walk(root):
    for f in fs:
        if not f.endswith('.swift'): continue
        p=os.path.join(dp,f)
        for i,l in enumerate(open(p),1):
            for m in re.finditer(r'FootText\("((?:[^"\\]|\\.)*)"', l):
                out.append(dict(kind='foot',file=p[len(root)+1:],line=i,text=fill(m.group(1))))
            m=re.search(r'Text\("((?:[^"\\]|\\.){20,})"\)', l)
            if m and re.search(r'\.font\(\.lb(Caption|Small)\)', l) :
                out.append(dict(kind='caption',file=p[len(root)+1:],line=i,text=fill(m.group(1))))
json.dump(out,open('strings.json','w'),indent=0)
print(len(out))
