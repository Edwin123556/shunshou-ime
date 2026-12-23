// 多個三元模型的靜態內插：P = Σ λk·Pk（沒看過該前文的模型權重打折），重新正規化回退權重後輸出 ARPA。
// 用法：mixlm out.arpa minTriGain  λ1 a1.arpa  λ2 a2.arpa ...   （.tsv 為 n<TAB>詞<TAB>機率 格式）
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <fstream>
#include <iostream>
using namespace std;
typedef uint32_t u32;typedef uint64_t u64;
struct LM{double lam;vector<float> up,ub;vector<u64> bk;vector<float> bp,bb;vector<u32> bs;vector<u32> ts;vector<u32> tk;vector<float> tp;};
static unordered_map<string,int> id;static vector<string> wstr;
static int gid(const string&w){auto it=id.find(w);if(it!=id.end())return it->second;int k=wstr.size();id[w]=k;wstr.push_back(w);return k;}
static const float NOP=-99;
int W;
static void split(const string&s,vector<string>&o){o.clear();size_t i=0;while(i<s.size()){while(i<s.size()&&(s[i]==' '||s[i]=='\t'))i++;size_t j=i;while(j<s.size()&&s[j]!=' '&&s[j]!='\t')j++;if(j>i)o.push_back(s.substr(i,j-i));i=j;}}
struct RB{u32 a,b;float p,bo;};struct RT{u32 a,b,c;float p;};
static void load(LM&L,const char*fn,vector<RB>&B,vector<RT>&T,vector<pair<int,pair<float,float>>>&U){
  ifstream f(fn);string l;vector<string> a;const double L10=log(10.0);bool tsv=strstr(fn,".tsv");int sec=0;
  while(getline(f,l)){if(l.empty())continue;
    if(tsv){split(l,a);int n=atoi(a[0].c_str());float p=log(atof(a.back().c_str()));if(n==1)U.push_back({gid(a[1]),{p,0}});else if(n==2)B.push_back({(u32)gid(a[1]),(u32)gid(a[2]),p,0});else T.push_back({(u32)gid(a[1]),(u32)gid(a[2]),(u32)gid(a[3]),p});continue;}
    if(l[0]=='\\'){sec=l=="\\1-grams:"?1:l=="\\2-grams:"?2:l=="\\3-grams:"?3:0;continue;}if(!sec)continue;split(l,a);float p=atof(a[0].c_str())*L10;
    if(sec==1)U.push_back({gid(a[1]),{p,a.size()>2?(float)(atof(a[2].c_str())*L10):0}});
    else if(sec==2)B.push_back({(u32)gid(a[1]),(u32)gid(a[2]),p,a.size()>3?(float)(atof(a[3].c_str())*L10):0});
    else T.push_back({(u32)gid(a[1]),(u32)gid(a[2]),(u32)gid(a[3]),p});}
}
static int fb(const LM&L,u32 a,u32 b){u64 k=((u64)a<<32)|b;auto s=L.bk.begin()+L.bs[a],e=L.bk.begin()+L.bs[a+1];auto it=lower_bound(s,e,k);return it!=e&&*it==k?int(it-L.bk.begin()):-1;}
static double pbi(const LM&L,u32 a,u32 b,int*ix=nullptr){int i=fb(L,a,b);if(ix)*ix=i;if(i>=0)return exp(L.bp[i]);return exp(L.ub[a]+L.up[b]);}
static double ptri(const LM&L,int ctx,u32 b,u32 c){if(ctx>=0&&L.ts[ctx+1]>L.ts[ctx]){auto s=L.tk.begin()+L.ts[ctx],e=L.tk.begin()+L.ts[ctx+1];auto it=lower_bound(s,e,c);if(it!=e&&*it==c)return exp(L.tp[it-L.tk.begin()]);return exp(L.bb[ctx])*pbi(L,b,c);}return pbi(L,b,c);}
int main(int c,char**v){
  int K=(c-3)/2;vector<LM> M(K);vector<vector<RB>> RBs(K);vector<vector<RT>> RTs(K);vector<vector<pair<int,pair<float,float>>>> Us(K);double minGain=atof(v[2]);
  for(int k=0;k<K;k++){M[k].lam=atof(v[3+2*k]);load(M[k],v[4+2*k],RBs[k],RTs[k],Us[k]);fprintf(stderr,"%s: %zu %zu %zu\n",v[4+2*k],Us[k].size(),RBs[k].size(),RTs[k].size());}
  W=wstr.size();int bos=id["<s>"],unk=id["<unk>"];
  vector<u64> allB;
  for(int k=0;k<K;k++){LM&L=M[k];L.up.assign(W,-20);L.ub.assign(W,0);for(auto&u:Us[k]){L.up[u.first]=u.second.first;L.ub[u.first]=u.second.second;}
    // 沒給未知詞機率的模型：用最低值
    auto&B=RBs[k];sort(B.begin(),B.end(),[](const RB&x,const RB&y){return x.a!=y.a?x.a<y.a:x.b!=y.b?x.b<y.b:x.p>y.p;});B.erase(unique(B.begin(),B.end(),[](const RB&x,const RB&y){return x.a==y.a&&x.b==y.b;}),B.end());
    auto&T=RTs[k];sort(T.begin(),T.end(),[](const RT&x,const RT&y){return x.a!=y.a?x.a<y.a:x.b!=y.b?x.b<y.b:x.c!=y.c?x.c<y.c:x.p>y.p;});T.erase(unique(T.begin(),T.end(),[](const RT&x,const RT&y){return x.a==y.a&&x.b==y.b&&x.c==y.c;}),T.end());
    L.bk.resize(B.size());L.bp.resize(B.size());L.bb.resize(B.size());for(size_t i=0;i<B.size();i++){L.bk[i]=((u64)B[i].a<<32)|B[i].b;L.bp[i]=B[i].p;L.bb[i]=B[i].bo;}
    L.bs.assign(W+1,0);{size_t q=0;for(int w=0;w<W;w++){L.bs[w]=q;while(q<B.size()&&(int)B[q].a==w)q++;}L.bs[W]=B.size();}
    L.ts.assign(B.size()+1,0);size_t q=0;vector<RT> keep;keep.reserve(T.size());for(size_t i=0;i<B.size();i++){L.ts[i]=keep.size();while(q<T.size()&&(T[q].a<B[i].a||(T[q].a==B[i].a&&T[q].b<B[i].b)))q++;while(q<T.size()&&T[q].a==B[i].a&&T[q].b==B[i].b)keep.push_back(T[q++]);}L.ts[B.size()]=keep.size();
    T.swap(keep);L.tk.resize(T.size());L.tp.resize(T.size());for(size_t i=0;i<T.size();i++){L.tk[i]=T[i].c;L.tp[i]=T[i].p;}
    if(strstr(v[4+2*k],".tsv")){ // 由機率表重算回退權重
      for(int w=0;w<W;w++){double s=0,t=0;for(u32 i=L.bs[w];i<L.bs[w+1];i++){s+=exp(L.bp[i]);t+=exp(L.up[(u32)L.bk[i]]);}if(L.bs[w+1]>L.bs[w])L.ub[w]=log(max(1e-3,1-s)/max(1e-3,1-t));}
      for(size_t i=0;i<L.bk.size();i++){if(L.ts[i+1]==L.ts[i])continue;u32 b=(u32)L.bk[i];double s=0,t=0;for(u32 q=L.ts[i];q<L.ts[i+1];q++){s+=exp(L.tp[q]);t+=pbi(L,b,L.tk[q]);}L.bb[i]=log(max(1e-3,1-s)/max(1e-3,1-t));}}
    for(u64 x:L.bk)allB.push_back(x);}
  sort(allB.begin(),allB.end());allB.erase(unique(allB.begin(),allB.end()),allB.end());
  LM R;R.up.assign(W,0);R.ub.assign(W,0);double sl=0;for(auto&L:M)sl+=L.lam;
  {double Z=0;for(int w=0;w<W;w++){double p=0;for(auto&L:M)p+=L.lam/sl*exp(L.up[w]);if(w==bos)p=0;R.up[w]=p;Z+=p;}for(int w=0;w<W;w++)R.up[w]=w==bos?NOP:log(R.up[w]/Z);}
  R.bk=allB;R.bp.resize(allB.size());R.bb.assign(allB.size(),0);R.bs.assign(W+1,0);
  {size_t q=0;for(int w=0;w<W;w++){R.bs[w]=q;while(q<allB.size()&&(int)(allB[q]>>32)==w)q++;}R.bs[W]=allB.size();}
  for(int a=0;a<W;a++){if(R.bs[a]==R.bs[a+1])continue;vector<double> lk(K);double z=0;for(int k=0;k<K;k++){lk[k]=M[k].lam*(M[k].bs[a+1]>M[k].bs[a]?1.0:0.1);z+=lk[k];}
    double s=0,t=0;for(u32 i=R.bs[a];i<R.bs[a+1];i++){u32 b=(u32)allB[i];double p=0;for(int k=0;k<K;k++)p+=lk[k]/z*pbi(M[k],a,b);R.bp[i]=log(p);s+=p;t+=exp(R.up[b]);}
    if(s>0.999){double f=0.999/s;for(u32 i=R.bs[a];i<R.bs[a+1];i++)R.bp[i]+=log(f);s=0.999;}
    R.ub[a]=log((1-s)/max(1e-4,1-t));}
  fprintf(stderr,"mixed bi %zu\n",allB.size());
  // 三元
  vector<u32> ts(allB.size()+1);vector<u32> tk;vector<float> tp;size_t cand=0;vector<u32> cs;
  for(size_t i=0;i<allB.size();i++){ts[i]=tk.size();u32 a=allB[i]>>32,b=(u32)allB[i];int ix[8];cs.clear();vector<double> lk(K);double z=0;
    for(int k=0;k<K;k++){ix[k]=fb(M[k],a,b);bool h=ix[k]>=0&&M[k].ts[ix[k]+1]>M[k].ts[ix[k]];lk[k]=M[k].lam*(h?1.0:0.1);if(h)for(u32 q=M[k].ts[ix[k]];q<M[k].ts[ix[k]+1];q++)cs.push_back(M[k].tk[q]);z+=lk[k];}
    if(cs.empty())continue;sort(cs.begin(),cs.end());cs.erase(unique(cs.begin(),cs.end()),cs.end());cand+=cs.size();
    size_t st=tk.size();double s=0,t=0;for(u32 w:cs){double p=0;for(int k=0;k<K;k++)p+=lk[k]/z*(ix[k]>=0?ptri(M[k],ix[k],b,w):pbi(M[k],b,w));double q=pbi(R,b,w);
      if(minGain>0&&fabs(log(p/q))*p*exp(R.bp[i])*1e9<minGain&&fabs(log(p/q))<1.5)continue;tk.push_back(w);tp.push_back(log(p));s+=p;t+=q;}
    if(s>0.999){for(size_t q=st;q<tk.size();q++)tp[q]+=log(0.999/s);s=0.999;}
    R.bb[i]=tk.size()>st?log((1-s)/max(1e-4,1-t)):0;}
  ts[allB.size()]=tk.size();
  fprintf(stderr,"mixed tri %zu (cand %zu)\n",tk.size(),cand);
  FILE*o=fopen(v[1],"w");const double iL=1/log(10.0);fprintf(o,"\\data\\\nngram 1=%d\nngram 2=%zu\nngram 3=%zu\n\n\\1-grams:\n",W,allB.size(),tk.size());
  for(int w=0;w<W;w++)fprintf(o,"%.5f\t%s\t%.5f\n",R.up[w]*iL,wstr[w].c_str(),R.ub[w]*iL);
  fprintf(o,"\n\\2-grams:\n");for(size_t i=0;i<allB.size();i++)fprintf(o,"%.5f\t%s %s\t%.5f\n",R.bp[i]*iL,wstr[allB[i]>>32].c_str(),wstr[(u32)allB[i]].c_str(),R.bb[i]*iL);
  fprintf(o,"\n\\3-grams:\n");for(size_t i=0;i<allB.size();i++)for(u32 q=ts[i];q<ts[i+1];q++)fprintf(o,"%.5f\t%s %s %s\n",tp[q]*iL,wstr[allB[i]>>32].c_str(),wstr[(u32)allB[i]].c_str(),wstr[tk[q]].c_str());
  fprintf(o,"\n\\end\\\n");fclose(o);
}
