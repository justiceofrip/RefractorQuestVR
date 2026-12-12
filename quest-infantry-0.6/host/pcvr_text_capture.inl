void Text(const char* label,int x,int y,int w,HFONT font,COLORREF fg){
    if(!collecting||!*label){GdiText(label,x,y,w,font,fg);return;}
    GdiFlush();
    auto rgb=static_cast<const unsigned char*>(pixels),a=static_cast<const unsigned char*>(alphaPixels);
    int at=4*(y*width+x);unsigned bg=RGB(rgb[at+2],rgb[at+1],rgb[at]);
    unsigned base=a[at],face=font==titleFont?2u:font==normalFont?1u:0u;
    VrTextKey key{label,face,unsigned(w),fg,bg};
    auto& variants=textAtlas[key];
    if(std::any_of(variants.begin(),variants.end(),[&](const auto& v){return v.baseAlpha==base;})){
        GdiText(label,x,y,w,font,fg);return;
    }
    const auto pixel=[&](int index){return std::uint32_t(RGB(rgb[index+2],rgb[index+1],rgb[index]))|(std::uint32_t(a[index])<<24);};
    const int cols=std::min(w+1,width-x),rows=std::min(37,height-y);
    std::vector<std::uint32_t> before(cols*rows);
    for(int j=0;j<rows;++j)for(int k=0;k<cols;++k)before[j*cols+k]=pixel(4*((y+j)*width+x+k));
    GdiText(label,x,y,w,font,fg);GdiFlush();
    VrTextRun run;run.baseAlpha=base;
    for(int j=0;j<rows;++j){
        VrTextSpan span;
        for(int k=0;k<cols;++k){
            auto after=pixel(4*((y+j)*width+x+k)),prior=before[j*cols+k];
            if(after==prior){if(!span.rgba.empty()){run.spans.push_back(std::move(span));span={};}continue;}
            if(prior!=(bg|(base<<24)))return;
            if(span.rgba.empty()){span.x=k;span.y=j;}span.rgba.push_back(after);
        }
        if(!span.rgba.empty())run.spans.push_back(std::move(span));
    }
    variants.push_back(std::move(run));
}
