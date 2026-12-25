#include "model_toolchain/frontend.h"
#include "model_toolchain/qc_flags.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace model_toolchain {
namespace {
constexpr std::size_t maxBytes = 8*1024*1024;
struct Token {
    std::string text; std::size_t line=1, column=1; bool quoted=false;
    Token() = default;
    Token(std::string value,std::size_t row,std::size_t col):text(std::move(value)),line(row),column(col) {}
};
struct Failure : std::runtime_error {
    Token token;
    Failure(Token at, const std::string& message) : std::runtime_error(message), token(std::move(at)) {}
};
std::string lower(std::string s) {
    for (auto& c:s) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    return s;
}
std::string read(const std::filesystem::path& path,std::size_t byteLimit=maxBytes) {
    std::ifstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("cannot open input");
    std::string text;
    char buffer[4096];
    while(f.read(buffer,sizeof(buffer)) || f.gcount()) {
        if(text.size()+std::size_t(f.gcount())>byteLimit) throw std::runtime_error("input byte budget exceeded");
        text.append(buffer,std::size_t(f.gcount()));
    }
    if(!f.eof()) throw std::runtime_error("input read failed");
    return text;
}
std::vector<Token> lex(const std::string& text) {
    std::vector<Token> tokens;
    std::size_t i=0,line=1,col=1;
    auto advance=[&] { if(text[i++]=='\n') { ++line; col=1; } else ++col; };
    while(i<text.size()) {
        const char c=text[i];
        if(c==' '||c=='\t'||c=='\r'||c=='\n') { advance(); continue; }
        Token t{"",line,col};
        if(c=='\0') throw Failure(t,"NUL in input");
        if(c=='/' && i+1<text.size() && text[i+1]=='/') {
            while(i<text.size() && text[i]!='\n') advance();
            continue;
        }
        if(c=='/' && i+1<text.size() && text[i+1]=='*') {
            advance(); advance(); bool closed=false;
            while(i<text.size()) {
                if(text[i]=='*' && i+1<text.size() && text[i+1]=='/') { advance(); advance(); closed=true; break; }
                advance();
            }
            if(!closed) throw Failure(t,"unterminated block comment");
            continue;
        }
        if(c=='"') {
            t.quoted=true;
            advance(); bool closed=false;
            while(i<text.size()) {
                if(text[i]=='"') { advance(); closed=true; break; }
                if(text[i]=='\n'||text[i]=='\r'||text[i]=='\0') break;
                t.text+=text[i]; advance();
            }
            if(!closed) throw Failure(t,"unterminated quoted string");
        } else if(c=='{'||c=='}') { t.text+=c; advance(); }
        else {
            while(i<text.size()) {
                const char ch=text[i];
                if(ch==' '||ch=='\t'||ch=='\r'||ch=='\n'||ch=='{'||ch=='}') break;
                if(ch=='\0') throw Failure(t,"NUL in input");
                if(ch=='/' && i+1<text.size() && (text[i+1]=='/'||text[i+1]=='*')) break;
                t.text+=ch; advance();
            }
        }
        tokens.push_back(std::move(t));
        if(tokens.size()>300000) throw Failure(tokens.back(),"token budget exceeded");
    }
    return tokens;
}
int integer(const Token& t) {
    int value=0;
    auto r=std::from_chars(t.text.data(),t.text.data()+t.text.size(),value);
    if(r.ec!=std::errc{} || r.ptr!=t.text.data()+t.text.size()) throw Failure(t,"invalid integer token: "+t.text);
    return value;
}
double number(const Token& t) {
    std::istringstream stream(t.text); stream.imbue(std::locale::classic());
    double value=0;
    if(!(stream>>value) || stream.peek()!=std::char_traits<char>::eof() || !std::isfinite(value)) throw Failure(t,"invalid finite number");
    return value;
}
struct Cursor {
    std::vector<Token> tokens;
    std::size_t index=0;
    std::string source;
    std::size_t offset=0,sourceLine=1,totalTokens=0;
    Token last{};
    std::function<Token(Token)> transform;
    explicit Cursor(std::vector<Token> input):tokens(std::move(input)) {}
    explicit Cursor(std::string input):source(std::move(input)) {}
    void fill() {
        while(index==tokens.size()&&offset<source.size()) {
            auto end=source.find('\n',offset);
            if(end==std::string::npos)end=source.size();
            if(end-offset>64*1024)throw Failure(Token{"",sourceLine,1},"SMD line budget exceeded");
            const auto line=source.substr(offset,end-offset);
            if(line.find("/*")!=std::string::npos)throw Failure(Token{"",sourceLine,1},"SMD block comments unsupported");
            try { tokens=lex(line); }
            catch(const Failure& e) { auto at=e.token;at.line+=sourceLine-1;throw Failure(at,e.what()); }
            for(auto& t:tokens)t.line+=sourceLine-1;
            index=0;offset=end+(end<source.size());++sourceLine;
            totalTokens+=tokens.size();
            if(totalTokens>5000000)throw Failure(Token{"",sourceLine-1,1},"SMD token budget exceeded");
        }
    }
    const Token& peek() { fill();if(index==tokens.size())throw Failure(last,"unexpected end of input");return tokens[index]; }
    Token take() { auto t=peek();++index;if(transform)t=transform(std::move(t));last=t;return t; }
    bool at(const char* word) { return !done() && lower(peek().text)==word; }
    void expect(const char* word) { auto t=take(); if(lower(t.text)!=word) throw Failure(t,std::string("expected ")+word); }
    Token sameLine(const Token& start) {
        auto token=take();
        if(token.line!=start.line) throw Failure(token,"record crosses line boundary");
        return token;
    }
    void endLine(const Token& start) {
        if(!done() && peek().line==start.line) throw Failure(peek(),"unexpected fields on record");
    }
    bool done() { fill();return index==tokens.size(); }
};
void diagnostic(std::vector<Diagnostic>& out,const std::filesystem::path& path,const std::exception& e) {
    const auto* failure=dynamic_cast<const Failure*>(&e);
    out.push_back({"error",e.what(),path.string(),failure?failure->token.line:0,failure?failure->token.column:0});
}
bool inside(const std::filesystem::path& root,const std::filesystem::path& path) {
    auto r=root.begin(),p=path.begin();
    for(;r!=root.end();++r,++p) if(p==path.end()||*r!=*p) return false;
    return true;
}
}
bool CheckResult::ok() const { return diagnostics.empty(); }
SmdDocument parse_smd(const std::filesystem::path& file,std::vector<Diagnostic>& diagnostics) {
    SmdDocument doc;
    try {
        Cursor c{read(file,256*1024*1024)};
        c.expect("version"); auto version=c.take(); if(integer(version)!=1) throw Failure(version,"SMD version must be 1");
        c.expect("nodes"); std::map<int,int> parents; std::set<std::string> names;
        while(!c.at("end")) {
            const auto idToken=c.take(); const int id=integer(idToken); const auto name=c.sameLine(idToken); const int parent=integer(c.sameLine(idToken)); c.endLine(idToken);
            if(id<0 || !parents.emplace(id,parent).second) throw Failure(idToken,"invalid or duplicate SMD bone id");
            if(name.text.empty()||!names.insert(lower(name.text)).second) throw Failure(name,"empty or duplicate SMD bone name");
            if(doc.bones.size()>=128) throw Failure(idToken,"bone budget exceeded (128)");
            doc.bones.push_back({id,name.text,parent});
        }
        c.expect("end");
        if(parents.empty()) throw Failure(version,"SMD has no bones");
        for(const auto& [id,parent]:parents) {
            std::set<int> seen; int current=id;
            while(current!=-1) {
                if(!seen.insert(current).second) throw Failure(version,"SMD bone hierarchy cycle");
                auto found=parents.find(current);
                if(found==parents.end()) throw Failure(version,"SMD bone parent missing");
                current=found->second;
            }
            (void)parent;
        }
        c.expect("skeleton"); int last=-1; std::size_t poseCount=0;
        while(!c.at("end")) {
            c.expect("time"); auto time=c.take(); int frame=integer(time);
            if(frame<=last || (last==-1 && frame!=0)) throw Failure(time,"frames must start at 0 and strictly increase");
            last=frame; SmdDocument::Frame output{frame,{}}; std::set<int> seen;
            while(!c.at("time")&&!c.at("end")) {
                auto at=c.take(); const int bone=integer(at);
                if(!parents.count(bone)||!seen.insert(bone).second) throw Failure(at,"unknown or duplicate frame bone");
                SmdDocument::Pose pose{}; pose.bone=bone;
                double* values[]={&pose.x,&pose.y,&pose.z,&pose.rx,&pose.ry,&pose.rz};
                for(auto value:values) *value=number(c.sameLine(at));
                c.endLine(at);
                if(++poseCount>640000)throw Failure(at,"SMD pose budget exceeded");
                output.poses.push_back(pose);
            }
            if(seen.size()!=parents.size()) throw Failure(time,"incomplete SMD frame");
            if(doc.skeleton.size()>=5000) throw Failure(time,"frame budget exceeded");
            doc.skeleton.push_back(std::move(output));
        }
        c.expect("end"); doc.frames=doc.skeleton.size();
        if(!doc.frames) throw Failure(version,"SMD has no frames");
        if(!c.done()) {
            c.expect("triangles");
            while(!c.at("end")) {
                auto material=c.take(); if(material.text.empty()) throw Failure(material,"empty material");
                if(doc.triangleMaterials.size()>=1000000) throw Failure(material,"triangle budget exceeded");
                doc.triangleMaterials.push_back(material.text);
                for(int v=0;v<3;++v) {
                    auto at=c.take(); SmdDocument::Vertex vertex{}; vertex.bone=integer(at);
                    if(!parents.count(vertex.bone)) throw Failure(at,"unknown vertex bone");
                    double* values[]={&vertex.x,&vertex.y,&vertex.z,&vertex.nx,&vertex.ny,&vertex.nz,&vertex.u,&vertex.v};
                    for(auto value:values) *value=number(c.sameLine(at));
                    if(vertex.nx*vertex.nx+vertex.ny*vertex.ny+vertex.nz*vertex.nz<1e-12 && (vertex.nx!=0||vertex.ny!=0||vertex.nz!=0)) throw Failure(at,"invalid vertex normal");
                    // Optional links belong to this vertex line. Legacy SMD uses the parent bone alone.
                    if(!c.done() && c.peek().line==at.line) {
                        const int count=integer(c.take());
                        if(count<0||count>3) throw Failure(at,"weight count outside [0,3]");
                        double sum=0; std::set<int> used;
                        for(int w=0;w<count;++w) {
                            int bone=integer(c.sameLine(at)); double weight=number(c.sameLine(at));
                            if(!parents.count(bone)||!used.insert(bone).second||weight<0||weight>1) throw Failure(at,"invalid bone weight");
                            sum+=weight; vertex.weights.emplace_back(bone,weight);
                        }
                        if(count && std::abs(sum-1)>1e-4) throw Failure(at,"weights must sum to 1 in initial profile");
                    }
                    if(vertex.weights.empty()) vertex.weights.emplace_back(vertex.bone,1);
                    if(!c.done() && c.peek().line==at.line) throw Failure(c.peek(),"unexpected vertex option");
                    doc.vertices.push_back(std::move(vertex));
                }
            }
            c.expect("end");
        }
        if(!c.done()) throw Failure(c.take(),"unexpected trailing SMD data");
        doc.triangles=doc.triangleMaterials.size();
    } catch(const std::exception& e) { diagnostic(diagnostics,file,e); }
    return doc;
}
CheckResult check_qc(const std::filesystem::path& entry,std::size_t maxIncludeDepth,const ProjectSearchOptions& search) {
    CheckResult result; result.project.entry=entry;
    try {
        const auto absolute=std::filesystem::canonical(entry);
        const auto root=absolute.parent_path(); std::set<std::filesystem::path> active,dependencies;
        std::size_t scripts=0,totalBytes=0; std::set<std::string> modelNames,sequenceNames;
        if(search.contentRoots.size()>10)throw std::runtime_error("content root budget exceeded");
        std::vector<std::filesystem::path> contentRoots;
        for(const auto& path:search.contentRoots) {
            const auto canonical=std::filesystem::canonical(path);
            if(!std::filesystem::is_directory(canonical))throw std::runtime_error("content root is not a directory");
            contentRoots.push_back(canonical);
        }
        auto allowed=[&](const auto& path) {
            if(inside(root,path))return true;
            for(const auto& base:contentRoots)if(inside(base,path))return true;
            return false;
        };
        auto selectDependency=[&](const std::filesystem::path& primary) {
            if(!allowed(primary))throw std::runtime_error("dependency escapes configured roots");
            auto selected=primary;
            std::filesystem::path relative;
            bool mapped=false;
            for(const auto& base:contentRoots)if(inside(base,primary)) {relative=primary.lexically_relative(base);mapped=true;break;}
            if(mapped)for(const auto& base:contentRoots) {
                const auto candidate=std::filesystem::weakly_canonical(base/relative);
                if(!inside(base,candidate))throw std::runtime_error("search dependency escapes content root");
                if(std::filesystem::is_regular_file(candidate)){selected=candidate;break;}
            }
            return selected;
        };
        auto resolve=[&](std::string path) {
            std::replace(path.begin(),path.end(),'\\','/');
            const auto p=std::filesystem::weakly_canonical(root/path);
            return selectDependency(p);
        };
        std::vector<std::filesystem::path> directories{root};
        bool cdSet=false;
        double currentScale=1.0,currentMotionRollback=0.2;
        int minLod=0;
        std::array<double,3> currentOrigin{0,0,0},currentRotation{0,0,1.57079632679489661923};
        std::map<std::string,std::size_t> namedAnimations;
        std::map<std::string,std::vector<AnimationCommand>> commandLists;
        std::map<std::filesystem::path,double> loadedScales;
        std::map<std::filesystem::path,std::pair<std::array<double,3>,std::array<double,3>>> loadedTransforms;
        struct Macro { std::vector<std::string> parameters; std::vector<Token> body; };
        std::vector<std::pair<std::string,std::string>> variables;
        std::map<std::string,Macro> macros;
        std::size_t expansionCount=0,expandedBytes=0;
        auto expand=[&](Token token) {
            if(token.quoted) return token;
            std::string output;
            for(std::size_t i=0;i<token.text.size();) {
                const auto end=token.text[i]=='$'?token.text.find('$',i+1):std::string::npos;
                if(end==std::string::npos) { output+=token.text[i++];continue; }
                const auto key=lower(token.text.substr(i+1,end-i-1));
                const auto found=std::find_if(variables.begin(),variables.end(),[&](const auto& v){return v.first.compare(0,key.size(),key)==0;});
                if(found==variables.end()) throw Failure(token,"unknown variable token: "+key);
                output+=found->second;i=end+1;
                if(output.size()>64*1024) throw Failure(token,"expanded token budget exceeded");
            }
            expandedBytes+=output.size();
            if(expandedBytes>32*1024*1024) throw Failure(token,"preprocessor byte budget exceeded");
            token.text=std::move(output);return token;
        };
        std::function<void(const std::filesystem::path&,std::size_t)> visit;
        visit=[&](const auto& file,std::size_t depth) {
            try {
                if(depth>std::min(maxIncludeDepth,std::size_t(32))||++scripts>128) throw std::runtime_error("include depth/count budget exceeded");
                if(active.count(file)) { result.diagnostics.push_back({"error","include cycle detected",file.string(),0,0}); return; }
                active.insert(file);
                const auto text=read(file); totalBytes+=text.size();
                if(totalBytes>32*1024*1024) throw std::runtime_error("project script budget exceeded");
                dependencies.insert(file); const auto tokens=lex(text); Cursor c{tokens};
                c.transform=expand;
                while(!c.done()) {
                    const auto command=c.take(); const auto kind=lower(command.text);
                    if(!result.project.materialRenames.empty()&&(kind=="$body"||kind=="$bodygroup"||kind=="$animation"||kind=="$sequence"||kind=="$texturegroup"))
                        throw Failure(command,"material renames must follow all source and texturegroup declarations");
                    auto argument=[&](bool allowEmpty=false) {
                        auto value=c.take();
                        if(value.line!=command.line || (!allowEmpty&&value.text.empty()) || (!value.quoted&&!value.text.empty()&&value.text[0]=='$') || (!value.quoted&&(value.text=="{"||value.text=="}"))) throw Failure(value,"missing or unsupported command argument");
                        return value;
                    };
                    if(kind=="$definevariable") {
                        const auto name=argument();const auto value=argument(true);
                        if(variables.size()>=256) throw Failure(command,"variable count budget exceeded");
                        variables.emplace_back(lower(name.text),value.text);
                    } else if(kind=="$definemacro") {
                        const auto name=argument();Macro macro;
                        // A double backslash ends the parameter line and continues the body.
                        while(!c.done()&&c.peek().line==command.line&&c.peek().text!="\\\\") {
                            macro.parameters.push_back(lower(argument().text));
                            if(macro.parameters.size()>64) throw Failure(command,"macro parameter budget exceeded");
                        }
                        if(c.done()||c.peek().line!=command.line) throw Failure(command,"macro definition requires explicit continuation");
                        c.take();
                        bool continued=true;
                        while(continued&&!c.done()) {
                            const auto row=c.peek().line;continued=false;
                            while(!c.done()&&c.peek().line==row) {
                                auto token=c.tokens[c.index++];
                                if(token.text=="\\\\") { continued=true;break; }
                                macro.body.push_back(std::move(token));
                            }
                            if(continued&&!c.done()&&c.peek().line==row) throw Failure(command,"macro continuation must end line");
                        }
                        if(macros.size()>=256) throw Failure(command,"macro count budget exceeded");
                        macros.emplace(lower(name.text),std::move(macro));
                    } else if(!kind.empty()&&kind[0]=='$'&&macros.count(kind.substr(1))) {
                        if(++expansionCount>4096) throw Failure(command,"macro expansion budget exceeded");
                        const auto& macro=macros.at(kind.substr(1));
                        std::map<std::string,std::string> values;
                        for(const auto& parameter:macro.parameters)values.emplace(parameter,argument(true).text);
                        std::vector<Token> body=macro.body;
                        const auto firstLine=body.empty()?command.line:body.front().line;
                        for(auto& token:body) {
                            token.line=command.line+(token.line-firstLine);
                            if(!token.quoted&&!macro.parameters.empty()) {
                                std::string output;
                                for(std::size_t i=0;i<token.text.size();) {
                                    const auto end=token.text[i]=='$'?token.text.find('$',i+1):std::string::npos;
                                    if(end==std::string::npos) { output+=token.text[i++];continue; }
                                    const auto key=lower(token.text.substr(i+1,end-i-1));
                                    const auto found=values.find(key);
                                    if(found==values.end()) throw Failure(token,"unknown macro token: "+key);
                                    output+=found->second;i=end+1;
                                    if(output.size()>64*1024) throw Failure(token,"expanded macro token budget exceeded");
                                }
                                expandedBytes+=output.size();
                                if(expandedBytes>32*1024*1024) throw Failure(token,"preprocessor byte budget exceeded");
                                token.text=std::move(output);
                                token.quoted=true; // Pasted arguments are not recursively expanded.
                            }
                        }
                        if(c.tokens.size()+body.size()>300000) throw Failure(command,"expanded token count budget exceeded");
                        const auto lineShift=body.empty()?1:body.back().line-command.line+1;
                        for(auto i=c.index;i<c.tokens.size();++i)c.tokens[i].line+=lineShift;
                        c.tokens.insert(c.tokens.begin()+c.index,body.begin(),body.end());
                    } else if(kind=="$include") {
                        const auto path=argument();const auto selected=resolve(path.text);
                        result.project.dependencyEdges.push_back({file,selected,path.text,"include",path.line,path.column});
                        visit(selected,depth+1);
                    }
                    else if(kind=="$cd"||kind=="$pushd") {
                        const auto path=argument();
                        auto value=path.text;std::replace(value.begin(),value.end(),'\\','/');
                        const auto directory=std::filesystem::weakly_canonical((kind=="$cd"?root:directories.back())/value);
                        if(!allowed(directory)) throw Failure(path,"source directory escapes configured roots");
                        if(kind=="$cd") {
                            if(cdSet) throw Failure(command,"duplicate $cd");
                            cdSet=true;directories.assign(1,directory);
                        } else {
                            if(directories.size()>=32) throw Failure(command,"source directory stack budget exceeded");
                            directories.push_back(directory);
                        }
                    } else if(kind=="$popd") {
                        if(directories.size()>1) directories.pop_back();
                    } else if(kind=="$renamematerial") {
                        const auto from=argument(),to=argument();
                        auto valid=[](const auto& token){return !token.text.empty()&&token.text.size()<=255&&std::none_of(token.text.begin(),token.text.end(),[](unsigned char c){return c<32||c==127;});};
                        if(!valid(from)||!valid(to))throw Failure(command,"invalid material rename name");
                        if(result.project.materialRenames.size()>=128)throw Failure(command,"material rename budget exceeded");
                        result.project.materialRenames.emplace_back(from.text,to.text);
                    } else if(kind=="$origin") {
                        for(auto& value:currentOrigin)value=number(argument());
                        if(!c.done()&&c.peek().line==command.line&&!c.peek().text.empty()&&c.peek().text[0]!='$')
                            currentRotation[2]=(number(argument())+90)*std::acos(-1.0)/180;
                    } else if(kind=="$toolchain_node") {
                        const auto name=argument().text;auto& nodes=result.project.transitionNodes;if(nodes.size()>=128||std::find_if(nodes.begin(),nodes.end(),[&](const auto& existing){return lower(existing)==lower(name);})!=nodes.end())throw Failure(command,"recovered node budget or duplicate");nodes.push_back(name);
                    } else if(kind=="$toolchain_route") {
                        std::array<int,3> route;for(auto& index:route)index=integer(argument());if(route[0]<1||route[1]<1||route[2]<0||route[0]>128||route[1]>128||route[2]>128||result.project.recoveredTransitionRoutes.size()>=16384)throw Failure(command,"recovered route outside profile");result.project.recoveredTransitionRoutes.push_back(route);
                    } else if(kind=="$poseparameter") {
                        PoseParameter pose;pose.name=argument().text;
                        if(!c.done()&&c.peek().line==command.line)pose.start=number(argument());
                        if(!c.done()&&c.peek().line==command.line)pose.end=number(argument());
                        while(!c.done()&&c.peek().line==command.line){const auto option=argument();const auto key=lower(option.text);pose.looping=true;if(key=="wrap")pose.loop=pose.end-pose.start;else if(key=="loop")pose.loop=number(argument());else throw Failure(option,"unsupported pose parameter option");}
                        if(pose.name.empty()||pose.start>pose.end||(pose.looping&&pose.loop<=0)||result.project.poseParameters.size()>=24)throw Failure(command,"pose parameter outside profile");
                        for(const auto& prior:result.project.poseParameters)if(lower(prior.name)==lower(pose.name))throw Failure(command,"duplicate pose parameter");result.project.poseParameters.push_back(pose);
                    } else if(kind=="$calctransitions") {
                        result.project.calculateTransitions=true;
                    } else if(kind=="$skiptransition") {
                        std::vector<std::string> names;while(!c.done()&&c.peek().line==command.line){names.push_back(argument().text);if(names.size()>10)throw Failure(command,"skiptransition budget");}
                        for(const auto& name:names){auto& nodes=result.project.transitionNodes;if(std::find_if(nodes.begin(),nodes.end(),[&](const auto& node){return lower(node)==lower(name);})==nodes.end())nodes.push_back(name);}
                        if(result.project.transitionNodes.size()>128)throw Failure(command,"transition node budget");
                        for(const auto& from:names)for(const auto& to:names)if(lower(from)!=lower(to)){auto canonical=[&](const auto& name){return *std::find_if(result.project.transitionNodes.begin(),result.project.transitionNodes.end(),[&](const auto& existing){return lower(existing)==lower(name);});};result.project.transitionSkips.emplace_back(canonical(from),canonical(to));}
                        if(result.project.transitionSkips.size()>16384)throw Failure(command,"transition skip budget");
                    } else if(kind=="$root") {
                        const auto name=argument();if(name.text.empty())throw Failure(command,"empty root bone");
                        result.project.motionRoot=name.text;
                    } else if(kind=="$motionrollback") {
                        currentMotionRollback=number(argument());if(currentMotionRollback<0||currentMotionRollback>5000)throw Failure(command,"motionrollback outside profile");
                    } else if(kind=="$upaxis") {
                        const auto axis=lower(argument().text);const auto halfPi=std::acos(-1.0)/2;
                        currentRotation={0,0,halfPi};
                        if(axis=="x")currentRotation[1]=halfPi;
                        else if(axis=="-x")currentRotation[1]=-halfPi;
                        else if(axis=="y")currentRotation[0]=halfPi;
                        else if(axis=="-y")currentRotation[0]=-halfPi;
                        else if(axis!="z"&&axis!="-z")throw Failure(command,"unknown upaxis");
                    } else if(kind=="$scale") {
                        currentScale=number(argument());
                        if(currentScale<=0)throw Failure(command,"experimental scale must be positive");
                    } else if(kind=="$hierarchy"||kind=="$heirarchy"||kind=="$insertbone") {
                        const auto child=argument();
                        if(kind=="$insertbone")argument(); // Original insertion block is disabled; subparent is ignored.
                        const auto parent=argument(true);
                        if(result.project.boneHierarchy.size()>=128)throw Failure(command,"forced hierarchy budget exceeded");
                        result.project.boneHierarchy.emplace_back(child.text,parent.text);
                    } else if(kind=="$screenalign") {
                        const auto bone=argument();
                        if(bone.text.empty()||bone.text.size()>127||std::any_of(bone.text.begin(),bone.text.end(),[](unsigned char c){return c<32||c==127;}))throw Failure(bone,"invalid screenalign bone name");
                        std::uint32_t flags=8;
                        if(!c.done()&&c.peek().line==command.line&&!c.peek().text.empty()&&c.peek().text[0]!='$'){
                            const auto mode=argument();
                            if(lower(mode.text)=="cylinder")flags=16;
                            else if(lower(mode.text)!="sphere")throw Failure(mode,"unsupported screenalign mode");
                        }
                        if(result.project.screenAlignedBones.size()>=128)throw Failure(command,"screenalign count budget exceeded");
                        result.project.screenAlignedBones.emplace_back(bone.text,flags);
                    } else if(kind=="$bonesaveframe") {
                        const auto bone=argument();
                        if(bone.text.empty()||bone.text.size()>127)throw Failure(bone,"invalid bonesaveframe bone name");
                        std::uint32_t mask=0;
                        while(!c.done()&&c.peek().line==command.line){
                            const auto option=lower(argument().text);
                            if(option=="position")mask|=0x00200000u;
                            else if(option=="rotation")mask|=0x00400000u;
                            else throw Failure(command,"unsupported bonesaveframe option");
                        }
                        if(!mask)throw Failure(command,"bonesaveframe requires position and/or rotation");
                        if(result.project.boneSaveFrames.size()>=128)throw Failure(command,"bonesaveframe count budget exceeded");
                        result.project.boneSaveFrames.emplace_back(bone.text,mask);
                    } else if(kind=="$bonesaveframe") {
                        const auto bone=argument();
                        if(bone.text.empty()||bone.text.size()>127)throw Failure(bone,"invalid bonesaveframe bone name");
                        std::uint32_t mask=0;
                        while(!c.done()&&c.peek().line==command.line){
                            const auto option=lower(argument().text);
                            if(option=="position")mask|=0x00200000u;
                            else if(option=="rotation")mask|=0x00400000u;
                            else throw Failure(command,"unsupported bonesaveframe option");
                        }
                        if(!mask)throw Failure(command,"bonesaveframe requires position and/or rotation");
                        if(result.project.boneSaveFrames.size()>=128)throw Failure(command,"bonesaveframe count budget exceeded");
                        result.project.boneSaveFrames.emplace_back(bone.text,mask);
                    } else if(kind=="$bonemerge") {
                        const auto bone=argument();
                        if(bone.text.empty()||bone.text.size()>127||std::any_of(bone.text.begin(),bone.text.end(),[](unsigned char c){return c<32||c==127;}))throw Failure(bone,"invalid bonemerge bone name");
                        if(result.project.boneMerges.size()>=128)throw Failure(command,"bonemerge count budget exceeded");
                        result.project.boneMerges.push_back(bone.text);
                    } else if(kind=="$renamebone") {
                        const auto from=argument(),to=argument();
                        if(result.project.boneRenames.size()>=128)throw Failure(command,"bone rename budget exceeded");
                        result.project.boneRenames.emplace_back(from.text,to.text);
                    } else if(kind=="$checkuv") {
                        bool normalized=false;
                        while(!c.done()&&c.peek().line==command.line){
                            const auto option=argument();
                            if(lower(option.text)!="0to1")throw Failure(option,"experimental $checkuv supports only explicit 0to1");
                            normalized=true;
                        }
                        if(!normalized)throw Failure(command,"experimental $checkuv requires explicit 0to1; all-check mode unsupported");
                        result.project.checkNormalizedUvs=true;
                    } else if(kind=="$allowrootlods"||kind=="$minlod") {
                        const auto token=argument();
                        const auto parsed=number(token);
                        if(std::floor(parsed)!=parsed || parsed<std::numeric_limits<int>::min() || parsed>std::numeric_limits<int>::max())
                            throw Failure(command,"experimental LOD count must be an integer representable as int");
                        if(parsed<0||parsed>255)throw Failure(command,"experimental LOD count must be in [0,255]");
                        if(kind=="$minlod") minLod=static_cast<int>(parsed);
                        else result.project.headerMetadata.allowedRootLods=static_cast<std::uint8_t>(parsed);
                        const auto allowedRoot=result.project.headerMetadata.allowedRootLods.value_or(0);
                        if(allowedRoot>0&&allowedRoot<minLod)
                            result.project.headerMetadata.allowedRootLods=static_cast<std::uint8_t>(minLod);
                    } else if(kind=="$constantdirectionallight") {
                        const auto value=number(argument());
                        if(value<0||value>1)throw Failure(command,"experimental constant directional light must be in [0,1]");
                        result.project.headerMetadata.constantDirectionalLight=static_cast<std::uint8_t>(static_cast<float>(value)*255.0f);
                        result.project.headerFlags|=0x2000u;
                    } else if(kind=="$maxeyedeflection") {
                        const auto degrees=number(argument());
                        if(degrees<0||degrees>180)throw Failure(command,"experimental eye deflection must be in [0,180]");
                        result.project.headerMetadata.maxEyeDeflectionCosine=std::cos(degrees*std::acos(-1.0)/180);
                    } else if(kind=="$eyeposition"||kind=="$illumposition") {
                        const auto x=number(argument()),y=number(argument()),z=number(argument());
                        const std::array<double,3> value{-y,x,z};
                        if(kind=="$eyeposition")result.project.headerMetadata.eye=value;
                        else result.project.headerMetadata.illumination=value;
                    } else if(kind=="$bbox"||kind=="$cbox") {
                        std::array<double,6> value{};
                        for(auto& component:value)component=number(argument());
                        for(std::size_t axis=0;axis<3;++axis)
                            if(value[axis]>value[axis+3])throw Failure(command,"inverted QC bounds");
                        if(kind=="$bbox")result.project.headerMetadata.hull=value;
                        else result.project.headerMetadata.view=value;
                    } else if(kind=="$contents") {
                        // Source starts with CONTENTS_SOLID, then applies accumulated add/remove masks.
                        constexpr std::uint32_t solid=0x00000001u, grate=0x00000008u,
                            monster=0x02000000u, ladder=0x20000000u;
                        if(c.done()||c.peek().line!=command.line)
                            throw Failure(command,"$contents requires at least one flag");
                        std::uint32_t addFlags=0,removeFlags=0;
                        while(!c.done()&&c.peek().line==command.line) {
                            const auto token=argument();const auto flag=lower(token.text);
                            if(flag=="grate"){addFlags|=grate;removeFlags|=solid;}
                            else if(flag=="ladder")addFlags|=ladder;
                            else if(flag=="solid")addFlags|=solid;
                            else if(flag=="monster")addFlags|=monster;
                            else if(flag=="notsolid")removeFlags|=solid;
                            else throw Failure(token,"unsupported $contents flag: "+token.text);
                        }
                        result.project.contents|=addFlags;
                        result.project.contents&=~removeFlags;
                    } else if(kind=="$jointcontents") {
                        const auto bone=argument();
                        auto validBone=[](const Token& value){return !value.text.empty()&&value.text.size()<128&&std::none_of(value.text.begin(),value.text.end(),[](unsigned char c){return c<32||c==127;});};
                        if(!validBone(bone))throw Failure(command,"invalid joint contents bone");
                        if(c.done()||c.peek().line!=command.line)throw Failure(command,"$jointcontents requires at least one flag");
                        constexpr std::uint32_t solid=1u,grate=8u,monster=0x02000000u,ladder=0x20000000u;
                        std::uint32_t addFlags=0,removeFlags=0;
                        while(!c.done()&&c.peek().line==command.line){const auto token=argument();const auto flag=lower(token.text);if(flag=="grate"){addFlags|=grate;removeFlags|=solid;}else if(flag=="ladder")addFlags|=ladder;else if(flag=="solid")addFlags|=solid;else if(flag=="monster")addFlags|=monster;else if(flag=="notsolid")removeFlags|=solid;else throw Failure(token,"unsupported $jointcontents flag: "+token.text);}
                        const auto value=(solid|addFlags)&~removeFlags;
                        auto found=std::find_if(result.project.jointContents.begin(),result.project.jointContents.end(),[&](const auto& item){return lower(item.first)==lower(bone.text);});
                        if(found==result.project.jointContents.end())result.project.jointContents.emplace_back(bone.text,value);else found->second=value;
                    } else if(kind=="$jointsurfaceprop") {
                        const auto bone=argument(),property=argument();
                        auto valid=[](const Token& value){return !value.text.empty()&&value.text.size()<=4096&&std::none_of(value.text.begin(),value.text.end(),[](unsigned char c){return c<32||c==127;});};
                        if(!valid(bone)||!valid(property))throw Failure(command,"invalid joint surface property");
                        auto found=std::find_if(result.project.jointSurfaceProperties.begin(),result.project.jointSurfaceProperties.end(),[&](const auto& item){return lower(item.first)==lower(bone.text);});
                        if(found==result.project.jointSurfaceProperties.end())result.project.jointSurfaceProperties.emplace_back(bone.text,property.text);
                        else found->second=property.text;
                    } else if(kind=="$surfaceprop") {
                        const auto property=argument();
                        if(property.text.empty()||property.text.size()>4096||std::any_of(property.text.begin(),property.text.end(),[](unsigned char c){return c<32||c==127;}))throw Failure(property,"invalid surface property");
                        result.project.surfaceProperty=property.text;
                    } else if(kind=="$modelname") {
                        const auto name=argument();
                        if(!result.project.modelName.empty()) throw Failure(name,"duplicate $modelname");
                        auto p=std::filesystem::path(name.text);
                        if(p.is_absolute()||name.text.find("..")!=std::string::npos||lower(p.extension().string())!=".mdl") throw Failure(name,"invalid output model name");
                        result.project.modelName=name.text;
                    } else if(kind=="$cdmaterials") {
                        while(!c.done() && c.peek().line==command.line && (c.peek().text.empty()||c.peek().text[0]!='$'))
                            result.project.materialDirectories.push_back(argument(true).text);
                    }
                    else if(kind=="$attachment") {
                        if(result.project.attachments.size()>=128)throw Failure(command,"attachment count budget exceeded");
                        Attachment a;a.name=argument().text;a.bone=argument().text;
                        std::array<double,3> position{};for(auto& v:position)v=number(argument())*currentScale;
                        while(!c.done()&&c.peek().line==command.line){
                            const auto option=lower(argument().text);
                            if(option=="world_align")a.flags|=0x10000;
                            else if(option=="absolute"){
                                a.absolute=true;
                                // AngleIMatrix(RadianEuler): transpose Rz*Ry*Rx.
                                const auto sx=std::sin(currentRotation[0]),cx=std::cos(currentRotation[0]),sy=std::sin(currentRotation[1]),cy=std::cos(currentRotation[1]),sz=std::sin(currentRotation[2]),cz=std::cos(currentRotation[2]);
                                a.local={cz*cy,sz*cy,-sy,0,
                                         cz*sy*sx-sz*cx,sz*sy*sx+cz*cx,cy*sx,0,
                                         cz*sy*cx+sz*sx,sz*sy*cx-cz*sx,cy*cx,0};
                            }
                            else if(option=="rotate"){
                                std::array<double,3> angle{};for(auto& v:angle)v=number(argument())*0.01745329251994329577;
                                const auto sp=std::sin(angle[0]),cp=std::cos(angle[0]),sy=std::sin(angle[1]),cy=std::cos(angle[1]),sr=std::sin(angle[2]),cr=std::cos(angle[2]);
                                a.local={cp*cy,sr*sp*cy-cr*sy,cr*sp*cy+sr*sy,0,
                                         cp*sy,sr*sp*sy+cr*cy,cr*sp*sy-sr*cy,0,
                                         -sp,sr*cp,cr*cp,0};
                            }else if(option=="x_and_z_axes"){
                                std::array<double,3> x{},z{},y{};for(auto& v:x)v=number(argument());for(auto& v:z)v=number(argument());
                                auto normalize=[&](std::array<double,3>& v){double n=std::hypot(v[0],v[1],v[2]);if(!std::isfinite(n)||n<1e-12)throw Failure(command,"degenerate attachment axes");for(auto& c:v)c/=n;};
                                normalize(x);double dot=0;for(unsigned i=0;i<3;++i)dot+=x[i]*z[i];for(unsigned i=0;i<3;++i)z[i]-=dot*x[i];normalize(z);
                                y={z[1]*x[2]-z[2]*x[1],z[2]*x[0]-z[0]*x[2],z[0]*x[1]-z[1]*x[0]};
                                for(unsigned i=0;i<3;++i){a.local[i*4]=x[i];a.local[i*4+1]=y[i];a.local[i*4+2]=z[i];}
                            }else throw Failure(command,"unsupported attachment option: "+option);
                        }
                        for(unsigned i=0;i<3;++i)a.local[i*4+3]=position[i];
                        for(auto v:a.local)if(!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max())throw Failure(command,"attachment outside binary32 range");
                        result.project.attachments.push_back(std::move(a));
                    }
                    else if(kind=="$hboxset") {
                        if(result.project.hitboxSets.size()>=32)throw Failure(command,"hitbox set budget exceeded");
                        result.project.hitboxSets.push_back({argument().text,{}});
                    }
                    else if(kind=="$hbox") {
                        if(result.project.hitboxSets.empty())result.project.hitboxSets.push_back({"default",{}});
                        Hitbox box;box.group=integer(argument());box.bone=argument().text;
                        for(auto& value:box.bounds){value=number(argument())*currentScale;
                            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())throw Failure(command,"hitbox outside binary32 range");}
                        if(!c.done()&&c.peek().line==command.line&&!c.peek().text.empty()&&(c.peek().quoted||c.peek().text[0]!='$'))box.name=argument(true).text;
                        auto& boxes=result.project.hitboxSets.back().boxes;
                        if(boxes.size()>=128)throw Failure(command,"hitbox count budget exceeded");
                        boxes.push_back(std::move(box));
                    }
                    else if(kind=="$texturegroup") {
                        if(!result.project.textureGroups.empty())throw Failure(command,"only one texturegroup is supported");
                        TextureGroup group;group.name=argument().text;
                        if(c.done()||c.take().text!="{")throw Failure(command,"texturegroup requires opening brace");
                        std::size_t entries=0;
                        while(!c.done()&&c.peek().text!="}"){
                            if(c.take().text!="{")throw Failure(command,"texturegroup requires family brace");
                            std::vector<std::string> family;
                            while(!c.done()&&c.peek().text!="}"){
                                const auto token=c.take();
                                if(token.text.empty()||token.text=="{"||token.text[0]=='$'||token.text.size()>4096||token.text.find('\0')!=std::string::npos)
                                    throw Failure(token,"invalid texturegroup material");
                                if(++entries>65536)throw Failure(token,"texturegroup entry budget exceeded");
                                family.push_back(token.text);
                            }
                            if(c.done()||c.take().text!="}"||family.empty())throw Failure(command,"empty or unterminated texturegroup family");
                            if(!group.families.empty()&&family.size()!=group.families.front().size())throw Failure(command,"texturegroup family widths differ");
                            group.families.push_back(std::move(family));
                            if(group.families.size()>256)throw Failure(command,"texturegroup family budget exceeded");
                        }
                        if(c.done()||c.take().text!="}"||group.families.empty())throw Failure(command,"empty or unterminated texturegroup");
                        result.project.textureGroups.push_back(std::move(group));
                    }
                    else if(kind=="$bodygroup") {
                        const auto name=argument();
                        if(!modelNames.insert(lower(name.text)).second)throw Failure(name,"duplicate source name");
                        ProjectDocument::BodyGroup group{name.text,{}};
                        if(c.done()||c.take().text!="{")throw Failure(command,"bodygroup requires opening brace");
                        while(!c.done()&&c.peek().text!="}"){
                            const auto option=c.take();const auto key=lower(option.text);
                            if(group.options.size()>=32)throw Failure(option,"bodygroup option budget exceeded");
                            if(key=="blank")group.options.push_back({true,0});
                            else if(key=="studio"){
                                if(c.done())throw Failure(option,"bodygroup studio requires SMD path");
                                const auto path=c.take();
                                if(path.text.empty()||path.text=="{"||path.text=="}"||path.text[0]=='$')throw Failure(path,"bodygroup studio requires SMD path");
                                ProjectDocument::Source source;source.kind="body";source.name=name.text+"_option_"+std::to_string(group.options.size());source.path=path.text;source.origin=directories.back();source.line=path.line;source.column=path.column;
                                auto normalized=path.text;std::replace(normalized.begin(),normalized.end(),'\\','/');
                                const auto dependency=selectDependency(std::filesystem::weakly_canonical(source.origin/normalized));
                                if(lower(dependency.extension().string())!=".smd")throw Failure(path,"only explicit SMD sources are supported");
                                source.resolvedPath=dependency;source.loadScale=loadedScales.emplace(dependency,currentScale).first->second;
                                const auto transform=loadedTransforms.emplace(dependency,std::make_pair(currentOrigin,currentRotation)).first->second;
                                source.adjustment=transform.first;source.rotation=transform.second;
                                group.options.push_back({false,result.project.sources.size()});
                                result.project.dependencyEdges.push_back({file,dependency,source.path,source.kind,path.line,path.column});dependencies.insert(dependency);
                                result.project.sources.push_back(std::move(source));
                                if(result.project.sources.size()>128)throw Failure(command,"source count budget exceeded");
                            }else throw Failure(option,"unsupported bodygroup option: "+option.text);
                        }
                        if(c.done()||c.take().text!="}"||group.options.empty())throw Failure(command,"empty or unterminated bodygroup");
                        if(group.options.size()==1&&!group.options.front().blank)
                            result.project.sources[group.options.front().sourceIndex].name=group.name;
                        result.project.bodyGroups.push_back(std::move(group));
                        if(result.project.bodyGroups.size()>128)throw Failure(command,"bodygroup count budget exceeded");
                    }
                    else if(kind=="$weightlist"||kind=="$defaultweightlist"){
                        AnimationWeightList list;
                        if(kind=="$weightlist"){
                            list.name=argument().text;
                            for(const auto& old:result.project.weightLists)if(lower(old.name)==lower(list.name))throw Failure(command,"duplicate weightlist");
                            if(result.project.weightLists.size()>=128)throw Failure(command,"weightlist budget");
                        }
                        const bool block=!c.done()&&!c.peek().quoted&&c.peek().text=="{";if(block)c.take();
                        while(!c.done()&&(block||c.peek().line==command.line)){
                            if(!c.peek().quoted&&c.peek().text=="}")break;
                            auto bone=c.take();
                            if((!bone.quoted&&(bone.text=="{"||bone.text=="}"||(!bone.text.empty()&&bone.text[0]=='$')))||bone.text.empty()||c.done())throw Failure(bone,"invalid weight bone");
                            const auto token=c.take();if(token.line!=bone.line)throw Failure(token,"weight must follow bone on same line");
                            const auto weight=number(token);
                            if(weight<0||weight>1)throw Failure(bone,"weight outside [0,1]");
                            if(!bone.quoted&&lower(bone.text)=="posweight"){
                                if(list.entries.empty()||(list.entries.back().rotation==0&&weight>0))throw Failure(bone,"invalid position weight");
                                list.entries.back().position=weight;
                            }else{
                                if(list.entries.size()>=128)throw Failure(bone,"weight bone budget");
                                list.entries.push_back({bone.text,weight,weight});
                            }
                        }
                        if(block&&(c.done()||c.take().text!="}"))throw Failure(command,"unterminated weightlist");
                        if(kind=="$defaultweightlist")result.project.weightLists[0]=std::move(list);else result.project.weightLists.push_back(std::move(list));
                    }
                    else if(kind=="$body"||kind=="$sequence"||kind=="$animation"||kind=="$cmdlist") {
                        const auto name=argument(); const auto path=kind=="$cmdlist"?name:argument();
                        if(kind=="$cmdlist"&&(name.text.empty()||commandLists.size()>=128||commandLists.count(lower(name.text))))throw Failure(name,"command list count or duplicate");
                        auto& names=kind=="$body"?modelNames:sequenceNames;
                        if(kind=="$animation"){
                            if(namedAnimations.count(lower(name.text)))throw Failure(name,"duplicate animation name");
                        }
                        if(kind!="$animation"&&kind!="$cmdlist"&&!names.insert(lower(name.text)).second) throw Failure(name,"duplicate source name");
                        ProjectDocument::Source source;
                        source.kind=kind.substr(1);source.name=name.text;source.path=path.text;source.origin=directories.back();source.line=command.line;source.column=command.column;
                        source.adjustment=currentOrigin;source.rotation=currentRotation;source.motionRollback=currentMotionRollback;
                        const bool reference=kind=="$sequence"&&namedAnimations.count(lower(path.text));
                        if(reference){
                            const auto index=namedAnimations.at(lower(path.text));
                            source=result.project.sources.at(index);source.kind="sequence";source.name=name.text;source.line=command.line;source.column=command.column;
                            source.animationReference=index;
                            source.metadata={};
                            result.project.dependencyEdges.push_back({file,source.resolvedPath,path.text,"animation-reference",path.line,path.column});
                        }
                        std::set<std::string> options;
                        const bool block=kind!="$body"&&!c.done()&&!c.peek().quoted&&c.peek().text=="{";
                        if(block)c.take();
                        while(!c.done() && (block||c.peek().line==command.line) && (c.peek().quoted||c.peek().text.empty()||c.peek().text[0]!='$')) {
                            if(block&&!c.peek().quoted&&c.peek().text=="}")break;
                            auto option=c.take(); const auto key=lower(option.text);
                            if(kind=="$body") throw Failure(option,"unsupported body source option");
                            if(kind=="$cmdlist"&&key!="cmdlist"&&key!="compress"&&key!="numframes"&&key!="noanimation"&&key!="lineardelta"&&key!="splinedelta"&&key!="subtract"&&key!="presubtract"&&key!="derivative"&&key!="weightlist"&&key!="match"&&key!="walkframe"&&key!="walkalign"&&key!="walkalignto"&&key!="fixuploop"&&key!="rotateto"&&key!="alignto"&&key!="align"&&key!="alignbone"&&key!="alignboneto"&&key!="counterrotate"&&key!="counterrotateto"&&key!="matchblend"&&key!="worldspaceblend"&&key!="worldspaceblendloop")throw Failure(option,"unsupported command list instruction");
                            const bool repeat=key=="blendlayer"||key=="addlayer"||key=="cmdlist"||key=="compress"||key=="numframes"||key=="event"||key=="subtract"||key=="presubtract"||key=="lineardelta"||key=="splinedelta"||key=="noanimation"||key=="derivative"||key=="weightlist"||key=="match"||key=="walkframe"||key=="fixuploop"||key=="rotateto"||key=="alignto"||key=="align"||key=="alignbone"||key=="alignboneto"||key=="counterrotateto"||key=="counterrotate"||key=="matchblend"||key=="worldspaceblend"||key=="worldspaceblendloop"||key=="toolchain_movement"||key=="walkalign"||key=="walkalignto";
                            if(!repeat&&!options.insert(key).second)throw Failure(option,"duplicate source option");
                            auto value=[&](){auto v=c.take();if(v.line!=option.line||(!v.quoted&&(v.text=="{"||v.text=="}"||(!v.text.empty()&&v.text[0]=='$'))))throw Failure(v,"missing animation option argument");return v;};
                            if(key=="cmdlist"){
                                const auto list=value();const auto found=commandLists.find(lower(list.text));if(found==commandLists.end())throw Failure(list,"unknown earlier command list");
                                if(found->second.size()>128-source.commands.size())throw Failure(option,"animation command budget exceeded");source.commands.insert(source.commands.end(),found->second.begin(),found->second.end());
                            }
                            else if(key=="fps") { auto value=c.take();if(value.line!=option.line||(!value.quoted&&!value.text.empty()&&value.text[0]=='$'))throw Failure(value,"missing fps argument");source.fps=number(value); if(source.fps<=0||source.fps>1000) throw Failure(option,"fps outside (0,1000]"); }
                            else if(key=="loop") source.loop=true;
                            else if(key=="lx"||key=="ly"||key=="lz"||key=="lzr"||key=="lm")source.motionType|=key=="lx"?64:key=="ly"?128:key=="lz"?256:key=="lzr"?2048:4096;
                            else if(key=="motionrollback"){source.motionRollback=number(value());if(source.motionRollback<0||source.motionRollback>5000)throw Failure(option,"motionrollback outside profile");}
                            else if(key=="toolchain_movement"){
                                ProjectDocument::Source::RecoveredMovement movement;movement.endFrame=integer(value());const auto flags=integer(value());
                                if(movement.endFrame<1||flags<0||!(flags&2496)||(flags&~6592)||source.recoveredMovements.size()>=64)throw Failure(option,"recovered movement outside profile");
                                movement.flags=unsigned(flags);movement.v0=number(value());movement.v1=number(value());movement.angle=number(value());
                                for(auto& coordinate:movement.direction)coordinate=number(value());for(auto& coordinate:movement.position)coordinate=number(value());
                                if(movement.v0<0||movement.v1<0)throw Failure(option,"negative recovered movement speed");source.recoveredMovements.push_back(movement);
                            }
                            else if(key=="x"||key=="y"||key=="z"||key=="xr"||key=="yr"||key=="zr")source.lockedMotionAxes|=key=="x"?1:key=="y"?2:key=="z"?4:key=="xr"?8:key=="yr"?16:32;
                            else if(key=="predelta"||key=="delta"){source.delta=true;if(key=="delta")source.metadata.flags|=16u;}
                            else if(key=="post")source.metadata.flags|=16u;
                            else if(key=="noanimation"||key=="lineardelta"||key=="splinedelta"){
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({key=="noanimation"?AnimationCommand::Kind::NoAnimation:key=="lineardelta"?AnimationCommand::Kind::LinearDelta:AnimationCommand::Kind::SplineDelta,0});
                            }
                            else if(key=="startloop"){source.loopStart=integer(value());if(source.loopStart<0)throw Failure(option,"negative startloop");source.loop=true;}
                            else if(key=="fudgeloop"){source.fudgeLoop=true;source.loop=true;}
                            else if(key=="weightlist"){
                                const auto name=value();std::size_t index=1;
                                while(index<result.project.weightLists.size()&&lower(result.project.weightLists[index].name)!=lower(name.text))++index;
                                if(index==result.project.weightLists.size()||source.commands.size()>=128)throw Failure(option,"unknown weightlist or command budget");
                                source.commands.push_back({AnimationCommand::Kind::Weights,0,index});
                            }
                            else if(key=="derivative"){
                                const auto scale=number(value());
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({AnimationCommand::Kind::Derivative,0,0,scale});
                            }
                            else if(key=="counterrotateto"||key=="counterrotate"){
                                AnimationCommand command{AnimationCommand::Kind::CounterRotateTo,key=="counterrotate"?1:0};
                                if(!command.value)for(auto& angle:command.targetAngles){angle=number(value());if(std::abs(angle)>360000)throw Failure(option,"counterrotateto angle outside profile");}
                                command.bone=value().text;if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");source.commands.push_back(command);
                            }
                            else if(key=="rotateto"){
                                const auto angle=number(value());if(std::abs(angle)>360000||source.commands.size()>=128)throw Failure(option,"rotateto angle or command budget outside profile");
                                source.commands.push_back({AnimationCommand::Kind::RotateTo,0,0,angle});
                            }
                            else if(key=="fixuploop"){
                                const auto start=integer(value()),end=integer(value());
                                if(start>0||end<0||start<-5000||end>5000||start==end)throw Failure(option,"fixuploop requires negative start and positive end span");
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({AnimationCommand::Kind::FixupLoop,start,0,double(end)});
                            }
                            else if(key=="walkframe"){
                                const auto end=integer(value());if(end<1)throw Failure(option,"walkframe requires positive end frame");
                                unsigned flags=0;
                                while(!c.done()) {const auto axis=lower(c.peek().text);unsigned bit=axis=="lx"?64:axis=="ly"?128:axis=="lz"?256:axis=="lzr"?2048:axis=="lm"?4096:0;if(!bit)break;c.take();flags|=bit;}
                                if(!(flags&2496))throw Failure(option,"walkframe requires movement axes");
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({AnimationCommand::Kind::WalkFrame,end,flags});
                            }
                            else if(key=="walkalign"||key=="walkalignto"){
                                const auto end=integer(value());const auto name=value();const auto found=namedAnimations.find(lower(name.text));
                                if(end<1||found==namedAnimations.end()||source.commands.size()>=128)throw Failure(option,"walkalign frame, reference or budget invalid");
                                unsigned axes=0;while(!c.done()){const auto axis=lower(c.peek().text);const unsigned bit=axis=="lx"?64:axis=="ly"?128:axis=="lz"?256:axis=="lzr"?2048:axis=="lm"?4096:0;if(!bit)break;c.take();axes|=bit;}
                                if(!(axes&2496))throw Failure(option,"walkalign requires movement axes");
                                AnimationCommand command{AnimationCommand::Kind::WalkAlign,end,found->second,double(end),axes};
                                if(key=="walkalign"){command.targetAngles[0]=integer(value());command.scale=integer(value());if(command.targetAngles[0]<0||command.scale<0)throw Failure(option,"negative walkalign frame");}
                                source.commands.push_back(command);
                            }
                            else if(key=="alignto"||key=="align"||key=="alignbone"||key=="alignboneto"){
                                std::optional<std::string> bone;if(key=="alignbone"||key=="alignboneto")bone=value().text;
                                const auto name=value();const auto found=namedAnimations.find(lower(name.text));
                                if(found==namedAnimations.end()||source.commands.size()>=128)throw Failure(option,"unknown align animation or command budget");
                                unsigned axes=3;int from=0,to=0;
                                if(key=="align"||key=="alignbone"){
                                    axes=0;while(!c.done()){const auto axis=lower(c.peek().text);const unsigned bit=axis=="x"||axis=="lx"?1:axis=="y"||axis=="ly"?2:axis=="z"||axis=="lz"?4:axis=="xr"?8:axis=="yr"?16:axis=="zr"?32:axis=="lxr"?64:axis=="lyr"?128:axis=="lzr"?256:0;if(!bit)break;c.take();axes|=bit;}
                                    if(!axes)throw Failure(option,"align requires translation axes");from=integer(value());to=integer(value());
                                    if(from<0||to<0)throw Failure(option,"align requires nonnegative frames");
                                }
                                source.commands.push_back({AnimationCommand::Kind::AlignTo,from,found->second,double(to),axes,bone});
                            }
                            else if(key=="worldspaceblend"||key=="worldspaceblendloop"){
                                const auto name=value();const auto found=namedAnimations.find(lower(name.text));if(found==namedAnimations.end())throw Failure(option,"unknown worldspaceblend animation");
                                AnimationCommand command{AnimationCommand::Kind::WorldspaceBlend,0,found->second};command.scale=0;
                                if(key=="worldspaceblendloop"){command.value=integer(value());command.scale=1;if(command.value<0)throw Failure(option,"negative worldspaceblendloop phase outside profile");}
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");source.commands.push_back(command);
                            }
                            else if(key=="matchblend"){
                                const auto name=value();const auto found=namedAnimations.find(lower(name.text));if(found==namedAnimations.end())throw Failure(option,"unknown matchblend animation");
                                AnimationCommand command{AnimationCommand::Kind::MatchBlend,integer(value()),found->second};
                                command.scale=integer(value());command.targetAngles[0]=integer(value());command.targetAngles[1]=integer(value());
                                if(command.value<0||command.scale<0||command.targetAngles[0]>0||command.targetAngles[0]<-5000||command.targetAngles[1]<0||command.targetAngles[1]>5000||source.commands.size()>=128)throw Failure(option,"matchblend frames or window outside profile");
                                source.commands.push_back(command);
                            }
                            else if(key=="match"){
                                const auto name=value();const auto found=namedAnimations.find(lower(name.text));
                                if(found==namedAnimations.end())throw Failure(option,"unknown match animation");
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({AnimationCommand::Kind::Match,0,found->second});
                            }
                            else if(key=="subtract"||key=="presubtract"){
                                const auto name=value();const auto frame=integer(value());
                                const auto found=namedAnimations.find(lower(name.text));
                                if(found==namedAnimations.end()||frame<0)throw Failure(option,"unknown subtract animation or negative frame");
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({key=="subtract"?AnimationCommand::Kind::Subtract:AnimationCommand::Kind::PreSubtract,frame,found->second});
                            }
                            else if(key=="compress"||key=="numframes"){
                                const auto n=integer(value());if(n<1||n>5000)throw Failure(option,"animation command outside [1,5000]");
                                if(source.commands.size()>=128)throw Failure(option,"animation command budget exceeded");
                                source.commands.push_back({key=="compress"?AnimationCommand::Kind::Compress:AnimationCommand::Kind::NumFrames,n});
                            }
                            else if(kind=="$sequence"&&key=="posecycle"){
                                source.metadata.cyclePose=value().text;auto& poses=result.project.poseParameters;auto found=std::find_if(poses.begin(),poses.end(),[&](const auto& pose){return lower(pose.name)==lower(source.metadata.cyclePose);});
                                if(found==poses.end()){if(poses.size()>=24||source.metadata.cyclePose.empty())throw Failure(option,"cycle pose parameter budget or name");poses.push_back({source.metadata.cyclePose});}else source.metadata.cyclePose=found->name;source.metadata.flags|=128u;
                            }
                            else if(kind=="$sequence"&&(key=="node"||key=="transition"||key=="rtransition")){
                                auto node=[&](){const auto name=value().text;auto& nodes=result.project.transitionNodes;const auto found=std::find_if(nodes.begin(),nodes.end(),[&](const auto& existing){return lower(existing)==lower(name);});if(found!=nodes.end())return *found;if(nodes.size()>=128)throw Failure(option,"transition node budget");nodes.push_back(name);return name;};
                                source.metadata.entryNode=node();source.metadata.exitNode=key=="node"?source.metadata.entryNode:node();source.metadata.reverseTransition=key=="rtransition";
                            }
                            else if(kind=="$sequence"&&(key=="addlayer"||key=="blendlayer")){
                                const auto name=value();if(name.text.empty()||source.metadata.addLayers.size()>=32)throw Failure(option,"invalid layer name or layer budget");
                                SequenceMetadata::Layer layer;layer.name=name.text;layer.conditional=key=="blendlayer";
                                if(layer.conditional){
                                    for(auto& x:layer.range)x=number(value());
                                    while(!c.done()&&c.peek().line==option.line){
                                        const auto flag=lower(c.peek().text);
                                        if(flag=="poseparameter"){
                                            c.take();if(!layer.pose.empty())throw Failure(option,"duplicate layer pose parameter");
                                            layer.pose=value().text;layer.flags|=0x4000u;
                                        }else if(flag=="local"){
                                            c.take();layer.flags|=0x1000u;source.metadata.flags|=0x200u;
                                        }else if(flag=="xfade"||flag=="spline"||flag=="noblend"){
                                            c.take();layer.flags|=flag=="xfade"?0x80u:flag=="spline"?0x40u:0x200u;
                                        }else break;
                                    }
                                }
                                source.metadata.addLayers.push_back(std::move(layer));
                            }
                            else if(kind=="$sequence"&&(key=="fadein"||key=="fadeout")){
                                const auto n=number(value());if(n<0||n>std::numeric_limits<float>::max())throw Failure(option,"invalid sequence fade");
                                (key=="fadein"?source.metadata.fadeIn:source.metadata.fadeOut)=n;
                            }
                            else if(kind=="$sequence"&&(key=="hidden"||key=="snap"||key=="autoplay"||key=="realtime"))
                                source.metadata.flags|=key=="snap"?2u:key=="hidden"?0x400u:key=="autoplay"?8u:0x100u;
                            else if(kind=="$sequence"&&(key=="activity"||key.rfind("act_",0)==0)){
                                source.metadata.activity=key=="activity"?value().text:option.text;
                                source.metadata.activityWeight=integer(value());
                                if(source.metadata.activityWeight==0)throw Failure(option,"activity weight must be nonzero");
                            }
                            else if(kind=="$sequence"&&key=="event"){
                                if(source.metadata.events.size()>=1023)throw Failure(option,"sequence event budget exceeded");
                                SequenceMetadata::Event event;event.name=value().text;event.frame=integer(value());
                                if(!c.done()&&c.peek().line==option.line&&(c.peek().quoted||(c.peek().text!="}"&&c.peek().text!="{"&&!c.peek().text.empty()&&c.peek().text[0]!='$')))event.options=value().text;
                                source.metadata.events.push_back(std::move(event));
                            }
                            else if(key=="frame"||key=="frames"){
                                const auto first=c.take(),last=c.take();
                                if(first.line!=option.line||last.line!=option.line)throw Failure(option,"frame range requires two same-line integers");
                                source.frameRange=std::array<int,2>{integer(first),integer(last)};
                            }
                            else throw Failure(option,"unsupported sequence option: "+option.text);
                        }
                        if(block&&(c.done()||c.take().text!="}"))throw Failure(command,"unterminated animation/sequence block");
                        if(kind=="$cmdlist"){commandLists.emplace(lower(name.text),std::move(source.commands));continue;}
                        if(reference){
                            auto& declared=result.project.sources.at(*source.animationReference);
                            declared.fps=source.fps;declared.loop=source.loop;declared.frameRange=source.frameRange;declared.commands=source.commands;declared.loopStart=source.loopStart;declared.fudgeLoop=source.fudgeLoop;declared.delta=source.delta;declared.lockedMotionAxes=source.lockedMotionAxes;declared.motionType=source.motionType;declared.motionRollback=source.motionRollback;declared.recoveredMovements=source.recoveredMovements;declared.metadata.flags=(declared.metadata.flags&~16u)|(source.metadata.flags&16u);
                            result.project.sources.push_back(std::move(source));
                            if(result.project.sources.size()>128)throw Failure(command,"source count budget exceeded");
                            continue;
                        }
                        auto sourcePath=source.path;std::replace(sourcePath.begin(),sourcePath.end(),'\\','/');
                        const auto dependency=selectDependency(std::filesystem::weakly_canonical(source.origin/sourcePath));
                        if(lower(dependency.extension().string())!=".smd") throw Failure(path,"only explicit SMD sources are supported");
                        source.resolvedPath=dependency;
                        source.loadScale=loadedScales.emplace(dependency,currentScale).first->second;
                        const auto transform=loadedTransforms.emplace(dependency,std::make_pair(currentOrigin,currentRotation)).first->second;
                        if(kind=="$body") {source.adjustment=transform.first;source.rotation=transform.second;}
                        result.project.dependencyEdges.push_back({file,dependency,source.path,source.kind,path.line,path.column});
                        dependencies.insert(dependency);
                        if(kind=="$body")result.project.bodyGroups.push_back({name.text,{{false,result.project.sources.size()}}});
                        if(kind=="$animation"){
                            if(namedAnimations.size()>=128)throw Failure(command,"animation count budget exceeded");
                            namedAnimations.emplace(lower(name.text),result.project.sources.size());
                        }
                        result.project.sources.push_back(std::move(source));
                        if(result.project.sources.size()>128) throw Failure(command,"source count budget exceeded");
                    } else if(apply_qc_header_flag(kind,result.project.headerFlags)) {
                        // No arguments; the next token remains a top-level command.
                    } else throw Failure(command,"unsupported QC command: "+command.text);
                }
            } catch(const std::exception& e) { diagnostic(result.diagnostics,file,e); }
            active.erase(file);
        };
        visit(absolute,0);
        if(result.project.modelName.empty()) throw std::runtime_error("missing $modelname");
        if(modelNames.empty()||sequenceNames.empty()) throw std::runtime_error("initial profile requires a body and sequence");
        // Referenced animations are shared objects: later animation option edits
        // affect every sequence referencing the declaration, including earlier ones.
        for(auto& source:result.project.sources)if(source.animationReference){
            const auto& declared=result.project.sources.at(*source.animationReference);
            source.fps=declared.fps;source.loop=declared.loop;source.frameRange=declared.frameRange;source.commands=declared.commands;source.loopStart=declared.loopStart;source.fudgeLoop=declared.fudgeLoop;source.delta=declared.delta;source.lockedMotionAxes=declared.lockedMotionAxes;source.motionType=declared.motionType;source.motionRollback=declared.motionRollback;source.recoveredMovements=declared.recoveredMovements;source.metadata.flags=(source.metadata.flags&~16u)|(declared.metadata.flags&16u);
        }
        // Validate each source once; retain ordered canonical dependencies for determinism.
        std::set<std::filesystem::path> checked; std::uintmax_t sourceBytes=0;
        for(const auto& source:result.project.sources) {
            const auto& path=source.resolvedPath;
            if(!checked.insert(path).second) continue;
            sourceBytes+=std::filesystem::file_size(path);
            if(sourceBytes>128*1024*1024) throw std::runtime_error("project source byte budget exceeded");
            parse_smd(path,result.diagnostics);
        }
        result.project.dependencies.assign(dependencies.begin(),dependencies.end());
    } catch(const std::exception& e) { diagnostic(result.diagnostics,entry,e); }
    return result;
}
}
