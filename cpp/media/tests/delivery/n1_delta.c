// Private 15-position CPU falsifier. Compile as a single C11 TU next to
// 0eb5aa17f:n1_linked.c, without N1_BORROW. No change to the stock writer.
// n1_delta grid.pages fresh.rgba cli.mkv  (new scratch, control from 7c072353f)
#define main n1_file_entry
#include "n1_linked.c"
#undef main
#include <libavutil/mem.h>
#include <libavutil/sha.h>

// One immutable source for this entire process. Only position i-1 is a
// candidate base, and only if the receiver still has that exact picture.
// Position is in the request, not in the data. One extra byte selects
// full/reset, literal replacements, or unchanged (still encode a frame).
typedef struct { int at, size; uint8_t *data; } Frame;
enum { Full, Patch, Hold };
typedef struct {
    uint8_t mode;
    const uint8_t *map, *pages;
    int size; // payload only
    uint8_t *scratch;
} Message;
typedef struct {
    int compared, map_diff, dropped, union_pages, changed, pixels, bytes;
    int skipped, transmitted, peak_pin, peak_live, prior_read, staged;
} Stats;

static const uint8_t empty[Sites];
static Message delta(Frame prev, int canvas, Frame now, Stats *s);
static int eligible(int canvas, int i) { return i>0 && canvas==i-1; }

static void controls(void) {
    // A missing sender pin or a lost canvas must select Full *before*
    // inspecting either the old map or its payload. Only a hot transition
    // may dereference the previous record.
    uint8_t a[Sites+Page]={1}, b[Sites+Page]={1}, z[Sites]={0};
    for (int i=Sites;i<Sites+Page;i+=4) memcpy(a+i,black,4);
    memcpy(b,a,sizeof(b));
    b[sizeof(b)-1]=254; // alpha only, final pixel
    Frame one={1,sizeof(a),a}, two={2,sizeof(b),b}, gone={3,sizeof(z),z};
    Stats s={0};
    NEED(delta((Frame){1,0,NULL},1,two,&s).mode==Full);
    NEED(delta((Frame){1,sizeof(a),NULL},-1,two,&s).mode==Full);
    NEED(delta((Frame){0,sizeof(a),NULL},0,two,&s).mode==Full);
    NEED(delta(one,0,two,&s).mode==Full); // receiver stale
    NEED(delta(one,2,gone,&s).mode==Full); // sender stale
    NEED(delta(two,2,two,&s).mode==Full); // duplicate is not a successor
    NEED(!s.compared);
    Message m=delta(one,1,two,&s);
    NEED(m.mode==Patch && m.size==Page && m.map[0]==1 && !memcmp(m.pages,b+Sites,Page));
    NEED(s.bytes==1 && s.pixels==1);
    free(m.scratch);
    m=delta(two,2,gone,&s);
    NEED(m.mode==Patch && m.map[0]==1 && !memcmp(m.pages,a+Sites,Page));
    NEED(s.bytes==2 && s.dropped==1);
    free(m.scratch);
    // A disappearing page which was already opaque black is a real hold.
    m=delta(one,1,(Frame){2,sizeof(z),z},&s);
    NEED(m.mode==Hold && s.skipped==1 && s.bytes==2 && s.dropped==2);
    free(m.scratch);
}

static int larger(int a, int b) { return a>b ? a : b; }

static Message delta(Frame prev, int canvas, Frame now, Stats *s) {
    NEED(now.data && now.size>=Sites);
    int hot=eligible(canvas,now.at) && prev.at==canvas && prev.data;
    if (!hot) {
        s->transmitted+=1+now.size;
        s->peak_live=larger(s->peak_live,now.size);
        return (Message){Full,now.data,now.data+Sites,now.size-Sites,NULL};
    }

    // Align by (site,bit), never by byte offset into variable-length payloads.
    // Logical scan of both compact records. An absent operand is synthesized
    // locally, never fetched, and is black with alpha 255.
    int capacity=prev.size+now.size-Sites;
    uint8_t *buf=malloc(capacity), bg[Page];
    NEED(buf);
    memset(buf,0,Sites);
    for (int j=0;j<Page;j+=4) memcpy(bg+j,black,4);
    s->compared+=prev.size+now.size;
    s->prior_read+=prev.size;
    s->staged+=Sites;
    s->peak_pin=larger(s->peak_pin,prev.size);
    s->peak_live=larger(s->peak_live,prev.size+now.size+capacity);
    int a=Sites, b=Sites, out=Sites;
    for (int t=0;t<Sites;t++) {
        unsigned old=prev.data[t], cur=now.data[t];
        s->map_diff+=old!=cur;
        for (unsigned bits=old|cur;bits;bits&=bits-1) {
            unsigned bit=bits&-bits;
            const uint8_t *x=bg, *y=bg;
            if (old&bit) { x=prev.data+a; a+=Page; }
            if (cur&bit) { y=now.data+b; b+=Page; }
            else ++s->dropped;
            ++s->union_pages;
            int n=0;
            for (int j=0;j<Page;j+=4) {
                int channels=0;
                for (int k=j;k<j+4;k++) channels+=x[k]!=y[k];
                s->pixels+=channels!=0;
                n+=channels;
            }
            if (!n) continue;
            s->bytes+=n;
            ++s->changed;
            buf[t]|=(uint8_t)bit;
            // A disappearance is an explicit black replacement, not a hold.
            memcpy(buf+out,y,Page);
            s->staged+=Page;
            out+=Page;
        }
    }
    NEED(a==prev.size && b==now.size && out<=capacity);
    if (out==Sites) {
        ++s->skipped;
        ++s->transmitted;
        return (Message){Hold,empty,NULL,0,buf};
    }
    s->transmitted+=1+out;
    return (Message){Patch,buf,buf+Sites,out-Sites,buf};
}

// Full and Patch both carry one 8,100 B directory. A zero bit means
// background on Full, unchanged on Patch. No second support map crosses.
static Frame load(int fd, off_t offset, int i) {
    uint8_t mask[Sites];
    NEED(pread(fd,mask,Sites,offset)==Sites);
    int n=Sites;
    for (int t=0;t<Sites;t++) n+=Page*__builtin_popcount((unsigned)mask[t]);
    Frame f={i,n,malloc(n)};
    NEED(f.data);
    memcpy(f.data,mask,Sites);
    NEED(pread(fd,f.data+Sites,n-Sites,offset+Sites)==n-Sites);
    return f;
}

static void check_pin(struct AVSHA *sha) {
    // 12a7f9af4:docs/doperpowers/ledgers/2026-12-20-resource-fold.counts
    uint8_t digest[32];
    char hex[65];
    av_sha_final(sha,digest);
    av_free(sha);
    for (int j=0;j<32;j++) snprintf(hex+2*j,3,"%02x",digest[j]);
    printf("grid_sha256=%s\n",hex);
    NEED(!strcmp(hex,"8ae9f5ee2b632399fd58eac15817a83b8a238272cc4a53609ae531d26002eeb0"));
}

static void report(const char *label, Stats s) {
    printf("%s compared=%d prior_read=%d staged=%d map_octets_changed=%d disappeared=%d "
           "union_pages=%d changed_pages=%d equal_pages=%d pixels=%d rgba_bytes=%d "
           "zero_change_frames=%d transmitted=%d pin_peak=%d compact_live_peak=%d\n",
           label,s.compared,s.prior_read,s.staged,s.map_diff,s.dropped,s.union_pages,
           s.changed,s.union_pages-s.changed,s.pixels,s.bytes,s.skipped,s.transmitted,
           s.peak_pin,s.peak_live);
}

// Separate seek stress, never included in the chronological totals or
// fed to the encoder. Read only the requested compact record. Check the
// entire reconstructed picture against the fresh file on every request.
static void requests(int fd, const off_t *offset, const char *fresh) {
    enum { LoseSender=1, LoseCanvas=2 };
    static const struct { int position, loss, full; } plan[]={
        {0,0,1},{1,0,0},{5,0,1},{6,0,0},{6,0,1},{3,0,1},{4,0,0},
        {5,LoseSender,1},{6,0,0},{7,LoseCanvas,1},{8,0,0},{14,0,1},{13,0,1},{14,0,0}
    };
    FILE *raw=fopen(fresh,"rb");
    AVFrame *f=av_frame_alloc();
    NEED(raw && f);
    f->width=W; f->height=H; f->format=AV_PIX_FMT_BGRA;
    OK(av_frame_get_buffer(f,0));
    Frame prev={.at=-1};
    int canvas=-1, resets=0, baseline=0;
    Wire w={0};
    Stats s={0};
    for (size_t j=0;j<sizeof(plan)/sizeof(*plan);j++) {
        int i=plan[j].position;
        if (plan[j].loss==LoseCanvas) {
            canvas=-1;
            // Even a stale mask that happens to match the new support
            // must not hide a missing full clear on receiver recovery.
            for (int y=0;y<H;y++) memset(f->data[0]+y*f->linesize[0],0xa5,Pitch);
        }
        if (plan[j].loss==LoseSender || !eligible(canvas,i)) {
            free(prev.data);
            prev=(Frame){.at=-1};
        }
        Frame now=load(fd,offset[i],i);
        baseline+=now.size;
        int before=s.compared;
        Message m=delta(prev,canvas,now,&s);
        NEED((m.mode==Full)==plan[j].full);
        if (m.mode==Full) {
            NEED(before==s.compared);
            ++resets;
            for (int y=0;y<H;y++)
                for (int x=0;x<Pitch;x+=4) memcpy(f->data[0]+y*f->linesize[0]+x,black,4);
        } else NEED(eligible(canvas,i) && s.compared>before);
        scatter(&w,f,m.map,empty,(Input){.payload=m.pages,.bytes=m.size});
        free(m.scratch);
        free(prev.data);
        prev=now;
        canvas=i;
        NEED(!fseeko(raw,(off_t)i*Picture,SEEK_SET));
        for (int y=0;y<H;y++) {
            uint8_t row[Pitch];
            NEED(fread(row,1,Pitch,raw)==Pitch);
            const uint8_t *dst=f->data[0]+y*f->linesize[0];
            for (int k=0;k<Pitch;k++) NEED(row[k]==dst[(k&1) ? k : (k^2)]);
        }
    }
    free(prev.data);
    NEED(!fclose(raw));
    av_frame_free(&f);
    report("requests",s);
    printf("requests baseline=%d resets=%d reset_writes=%d page_writes=%d\n",
           baseline,resets,resets*Picture,w.pages*Page);
}

static void ordered(int fd, off_t *offset) {
    N1Writer *writer=begin(pending); // fresh black canvas
    struct AVSHA *sha=av_sha_alloc();
    NEED(sha);
    OK(av_sha_init(sha,256));
    Stats s={0};
    Frame prev={.at=-1};
    int canvas=-1, baseline=0;
    for (int i=0;i<N;i++) {
        offset[i]=baseline;
        Frame now=load(fd,offset[i],i);
        baseline+=now.size;
        av_sha_update(sha,now.data,now.size);
        Stats before=s;
        Message m=delta(prev,canvas,now,&s);
        NEED(i ? m.mode!=Full && eligible(canvas,i) : m.mode==Full);
        printf("i=%d mode=%s full=%d sent=%d drop=%d patch_pages=%d changed_pixels=%d "
               "changed_rgba_bytes=%d\n",i,m.mode==Full?"full":m.mode==Hold?"hold":"patch",
               now.size,s.transmitted-before.transmitted,s.dropped-before.dropped,
               s.changed-before.changed,s.pixels-before.pixels,s.bytes-before.bytes);
        // The pinned receiver sees only replacement addresses and literal
        // pages. On Hold its local all-zero mask makes no canvas writes.
        submit(writer,m.map,empty,(Input){.payload=m.pages,.bytes=m.size});
        free(m.scratch);
        free(prev.data);
        prev=now;
        canvas=i;
    }
    free(prev.data);
    struct stat st;
    NEED(!fstat(fd,&st) && st.st_size==baseline);
    check_pin(sha);
    end(writer); // writer's "wire" includes a local empty map for every Hold
    report("ordered",s);
    printf("baseline=%d saved=%d logical_comparison=%d; post-resolve only\n",
           baseline,baseline-s.transmitted,s.compared);
}

int main(int argc, char **argv) {
    NEED(argc==4);
    controls();
    int fd=open(argv[1],O_RDONLY);
    NEED(fd>=0);
    int tmp=mkstemp(pending);
    NEED(tmp>=0 && !atexit(cleanup) && !close(tmp));
    off_t offset[N];
    ordered(fd,offset);
    compare(argv[3],pending,argv[2]);
    requests(fd,offset,argv[2]);
    NEED(!close(fd) && !link(pending,"delta.mkv"));
    puts("PASS one-predecessor delta, gap/seek/duplicate/loss and closed FFV1 vs CLI and fresh");
    return 0;
}
