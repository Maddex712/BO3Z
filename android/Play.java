package dev.local.bo3z;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.fonts.Font;
import android.graphics.fonts.FontFamily;
import android.media.AudioAttributes;
import android.media.MediaPlayer;
import android.media.SoundPool;
import android.net.Uri;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public final class Play extends Activity implements GLSurfaceView.Renderer {
    static { System.loadLibrary("bo3z"); }
    private static native long load(String[] names,int[] handles) throws IOException;
    private static native byte[] font(long game);
    private static native long[] clips(int fd,int mapFd) throws IOException;
    private static native void initGL(long game) throws IOException;
    private static native void frame(long game,int width,int height,float dt,int keys,
            float forward,float right,float turn,float tilt,int[] state) throws IOException;
    private static native void destroy(long game);
    private static final ExecutorService io=Executors.newSingleThreadExecutor();
    private long session;
    private SoundPool audio;
    private int[] sound;
    private MediaPlayer[] streams;
    private GLSurfaceView view;
    private Overlay overlay;
    private final Controls controls=new Controls();
    private static final int STATE_SIZE=32;
    private final int[] state=new int[STATE_SIZE],previous=new int[STATE_SIZE];
    private int transformerStream,ritualCue=-1;
    private long clock;
    private int width,height;
    private volatile boolean failed,background;
    private static final int START=256,PAUSE=512;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getDecorView().setSystemUiVisibility(5894);
        String uri=getPreferences(0).getString("folder",null);
        if(uri==null) choose();else open(Uri.parse(uri));
    }
    private void choose() {
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(i,1);
    }
    @Override protected void onActivityResult(int req,int code,Intent data) {
        super.onActivityResult(req,code,data);
        if(req!=1 || code!=RESULT_OK || data==null || data.getData()==null){finish();return;}
        Uri uri=data.getData();
        try {
            getContentResolver().takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);
            getPreferences(0).edit().putString("folder",uri.toString()).apply();
        }catch(SecurityException ignored) {Log.i("BO3Z","Folder permission limited to this session");}
        open(uri);
    }
    private void report(Exception e) {
        Log.e("BO3Z","Could not start",e);
        runOnUiThread(()->{
            if(isDestroyed() || isFinishing())return;
            new AlertDialog.Builder(this).setTitle("Could not load Shadows of Evil")
                .setMessage(e.getMessage()).setPositiveButton("Choose folder",(d,i)->{
                    getPreferences(0).edit().remove("folder").apply();recreate();
                }).setNegativeButton("Exit",(d,i)->finish()).show();
        });
    }
    private Map<String,Uri> files(Uri tree,String id) throws IOException {
        Uri list=DocumentsContract.buildChildDocumentsUriUsingTree(tree,id);
        Map<String,Uri> result=new TreeMap<>();
        try(Cursor rows=getContentResolver().query(list,
                new String[]{Document.COLUMN_DOCUMENT_ID,Document.COLUMN_DISPLAY_NAME},null,null,null)) {
            if(rows==null)throw new IOException("Cannot read the selected folder");
            while(rows.moveToNext()) {
                String name=rows.getString(1).toLowerCase(Locale.ROOT);
                result.put(name,DocumentsContract.buildDocumentUriUsingTree(tree,rows.getString(0)));
            }
        }
        return result;
    }
    private ParcelFileDescriptor file(Map<String,Uri> index,String name) throws IOException {
        Uri uri=index.get(name);
        if(uri==null)throw new IOException("Missing "+name+". Choose the prepared folder or the Steam zone folder.");
        ParcelFileDescriptor p=getContentResolver().openFileDescriptor(uri,"r");
        if(p==null)throw new IOException("Cannot open "+name);
        return p;
    }
    private void open(Uri root) {
        TextView label=new TextView(this);
        label.setGravity(android.view.Gravity.CENTER);
        label.setText("Loading Shadows of Evil\u2026");
        setContentView(label);
        io.execute(()->{
            ArrayList<ParcelFileDescriptor> descriptors=new ArrayList<>();
            long pending=0;
            try {
                Map<String,Uri> index=files(root,DocumentsContract.getTreeDocumentId(root));
                ArrayList<String> names=new ArrayList<>();
                for(String name:new String[]{"zm_zod.ff","core_common.ff","zm_common.ff","en_core_ui.ff","zm_zod_patch.ff","zm_patch.ff"}){
                    descriptors.add(file(index,name));names.add(name);
                }
                for(String name:index.keySet())if(name.endsWith(".xpak")){
                    if(descriptors.size()>=260)throw new IOException("Too many packages");
                    descriptors.add(file(index,name));names.add(name.substring(0,name.length()-5));
                }
                int[] handles=new int[descriptors.size()];
                for(int i=0;i<handles.length;i++)handles[i]=descriptors.get(i).getFd();
                pending=load(names.toArray(new String[0]),handles);
                final long game=pending;
                byte[] bytes=font(game);
                ByteBuffer buffer=ByteBuffer.allocateDirect(bytes.length);
                buffer.put(bytes);buffer.flip();
                FontFamily family=new FontFamily.Builder(new Font.Builder(buffer).build()).build();
                Typeface face=new Typeface.CustomFallbackBuilder(family).build();
                if(!index.containsKey("zm_common.all.sabl") && index.containsKey("snd")) {
                    index=files(root,DocumentsContract.getDocumentId(index.get("snd")));
                    if(index.containsKey("all"))index=files(root,DocumentsContract.getDocumentId(index.get("all")));
                }
                try(ParcelFileDescriptor bank=file(index,"zm_common.all.sabl");
                    ParcelFileDescriptor level=file(index,"zm_zod.all.sabl")){
                    long[] offsets=clips(bank.getFd(),level.getFd());
                    AudioAttributes attrs=new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build();
                    SoundPool pool=new SoundPool.Builder().setMaxStreams(12).setAudioAttributes(attrs).build();
                    pool.setOnLoadCompleteListener((p,s,status)->Log.i("BO3Z","Sound "+s+" status "+status));
                    int[] ids=new int[offsets.length/4];
                    MediaPlayer[] players=new MediaPlayer[ids.length];
                    for(int i=0;i<ids.length;i++){
                        long offset=offsets[4*i],length=offsets[4*i+1];
                        if(length==0)continue;
                        var fd=(offsets[4*i+2]==0?bank:level).getFileDescriptor();
                        // SoundPool truncates decoded PCM above 1 MiB. Keep
                        // long sounds in their original bank, even when looping.
                        if(offsets[4*i+3]>1048576){
                            MediaPlayer player=new MediaPlayer();
                            try {
                                player.setAudioAttributes(attrs);
                                player.setDataSource(fd,offset,length);
                                player.prepare();
                                Log.i("BO3Z","Stream "+i+" duration "+player.getDuration());
                                players[i]=player;
                                continue;
                            }catch(IOException | RuntimeException e){
                                player.release();
                                Log.w("BO3Z","Stream "+i+" using short playback",e);
                            }
                        }
                        ids[i]=pool.load(fd,offset,length,1);
                    }
                    runOnUiThread(()->{
                        if(isDestroyed() || isFinishing()){
                            releaseStreams(players);pool.release();destroy(game);return;
                        }
                        session=game;audio=pool;sound=ids;streams=players;
                        showGame(face);
                    });
                    pending=0;
                }
            }catch(Exception e){report(e);}
            finally {
                if(pending!=0)destroy(pending);
                for(ParcelFileDescriptor p:descriptors)try{p.close();}catch(IOException ignored){}
            }
        });
    }
    private void showGame(Typeface face) {
        FrameLayout frame=new FrameLayout(this);
        view=new GLSurfaceView(this);
        view.setEGLContextClientVersion(3);
        view.setEGLConfigChooser(8,8,8,8,24,0);
        view.setPreserveEGLContextOnPause(true);
        view.setRenderer(this);
        view.setRenderMode(GLSurfaceView.RENDERMODE_WHEN_DIRTY);
        view.getHolder().setFixedSize(1280,720);
        frame.addView(view);
        overlay=new Overlay(face);
        frame.addView(overlay);
        setContentView(frame);
        view.setOnTouchListener((v,e)->{
            if(e.getActionMasked()==MotionEvent.ACTION_DOWN){
                controls.pulse(overlay.values[0]==1?4:START);
                view.requestRender();
            }
            return true;
        });
        if(background)view.onPause();
    }
    @Override public void onSurfaceCreated(GL10 gl,EGLConfig config) {
        try{initGL(session);clock=0;}
        catch(Exception e){failed=true;report(e);}
    }
    @Override public void onSurfaceChanged(GL10 gl,int w,int h){width=w;height=h;clock=0;}
    @Override public void onDrawFrame(GL10 gl) {
        if(failed || width<=0 || height<=0)return;
        try {
            long now=System.nanoTime();
            float dt=clock==0?0:Math.min(.1f,(now-clock)*1e-9f);
            clock=now;
            controls.read();
            frame(session,width,height,dt,controls.keys,controls.move,controls.strafe,controls.look,controls.pitch,state);
            // Don't redraw a paused, dead or ready screen at the panel refresh rate.
            if(state[0]==1 && !background)view.requestRender();
            for(int i=0;i<sound.length;i++) {
                int bits=state[i<32?11:i<64?23:30];
                if((bits&(1<<(i%32)))==0)continue;
                if(streams[i]!=null)playStream(streams[i],false);
                else if(sound[i]!=0)audio.play(sound[i],.65f,.65f,1,0,1);
            }
            updateRitualLoop(background?-1:state[31]);
            float gain=background?0:state[26]*.0025f;
            if(gain==0)stopTransformer();
            else if(transformerStream==0 && sound[state[27]]!=0)
                transformerStream=audio.play(sound[state[27]],gain,gain,2,-1,1);
            else if(transformerStream!=0 && state[26]!=previous[26])
                audio.setVolume(transformerStream,gain,gain);
            if(!Arrays.equals(state,previous) || overlay.values[0]<0) {
                if(state[0]!=previous[0] || state[4]!=previous[4] || state[12]!=previous[12] ||
                   state[20]!=previous[20] || state[21]!=previous[21] || state[22]!=previous[22] || state[24]!=previous[24])
                    Log.i("BO3Z","match "+Arrays.toString(state));
                System.arraycopy(state,0,previous,0,state.length);
                int[] copy=state.clone();
                runOnUiThread(()->{overlay.values=copy;overlay.invalidate();});
            }
        }catch(Exception e){failed=true;report(e);}
    }

    static final class Controls {
        int pulses,held,keys;
        boolean trigger,aim;
        float lx,ly,rx,ry,move,strafe,look,pitch;
        synchronized void pulse(int mask){pulses|=mask;}
        synchronized void change(int bit,boolean down){
            if(down) {if((held&bit)==0)pulses|=bit;held|=bit;}
            else held&=~bit;
        }
        static float axis(float v){
            float d=Math.max(0,(Math.abs(v)-.15f)/.85f);
            return Math.copySign(Math.min(1,d),v);
        }
        synchronized void stick(MotionEvent e) {
            lx=axis(e.getAxisValue(MotionEvent.AXIS_X));ly=-axis(e.getAxisValue(MotionEvent.AXIS_Y));
            rx=axis(e.getAxisValue(MotionEvent.AXIS_Z));ry=axis(e.getAxisValue(MotionEvent.AXIS_RZ));
            if(e.getDevice()!=null && e.getDevice().getMotionRange(MotionEvent.AXIS_Z)==null){
                rx=axis(e.getAxisValue(MotionEvent.AXIS_RX));ry=axis(e.getAxisValue(MotionEvent.AXIS_RY));
            }
            boolean fire=Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER),e.getAxisValue(MotionEvent.AXIS_GAS))>.45f;
            if(fire && !trigger && (held&4)==0)pulses|=4;
            trigger=fire;
            aim=Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER),e.getAxisValue(MotionEvent.AXIS_BRAKE))>.4f;
        }
        synchronized void read(){
            keys=pulses|(held&(1|8))|(aim?8:0);pulses=0;
            move=ly+((held&2048)!=0?1:0)-((held&4096)!=0?1:0);
            strafe=lx+((held&8192)!=0?1:0)-((held&16384)!=0?1:0);
            look=rx*(.42f+.58f*Math.abs(rx));pitch=ry*(.42f+.58f*Math.abs(ry));
            if((held&(TURN_LEFT|TURN_RIGHT))!=0)look=(held&TURN_LEFT)!=0?-.5f:.5f;
            if((held&(LOOK_UP|LOOK_DOWN))!=0)pitch=(held&LOOK_UP)!=0?-.5f:.5f;
        }
        synchronized void reset(){held=0;pulses=PAUSE;trigger=aim=false;lx=ly=rx=ry=0;}
    }
    private static final int TURN_LEFT=1<<17,TURN_RIGHT=1<<18,LOOK_UP=1<<19,LOOK_DOWN=1<<20;
    @Override public boolean onGenericMotionEvent(MotionEvent e){
        if(view!=null && e.isFromSource(InputDevice.SOURCE_JOYSTICK)){
            controls.stick(e);return true;
        }
        return super.onGenericMotionEvent(e);
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if(view==null || failed)return super.dispatchKeyEvent(e);
        int bit;
        switch(e.getKeyCode()) {
            case KeyEvent.KEYCODE_BUTTON_START:case KeyEvent.KEYCODE_ENTER:bit=START;break;
            case KeyEvent.KEYCODE_BUTTON_A:case KeyEvent.KEYCODE_SPACE:bit=2;break;
            case KeyEvent.KEYCODE_BUTTON_B:case KeyEvent.KEYCODE_BUTTON_THUMBR:bit=32;break;
            case KeyEvent.KEYCODE_BUTTON_X:bit=overlay.values[8]!=0 || overlay.values[19]!=0 || overlay.values[20]!=0?64:16;break;
            case KeyEvent.KEYCODE_BUTTON_Y:bit=128;break;
            case KeyEvent.KEYCODE_BUTTON_THUMBL:case KeyEvent.KEYCODE_SHIFT_LEFT:bit=1;break;
            case KeyEvent.KEYCODE_BUTTON_R2:case KeyEvent.KEYCODE_F:bit=4;break;
            case KeyEvent.KEYCODE_BUTTON_L2:bit=8;break;
            case KeyEvent.KEYCODE_BUTTON_R1:case KeyEvent.KEYCODE_E:bit=64;break;
            case KeyEvent.KEYCODE_BUTTON_L1:case KeyEvent.KEYCODE_DPAD_UP:bit=1024;break;
            case KeyEvent.KEYCODE_DPAD_LEFT:case KeyEvent.KEYCODE_A:bit=overlay.values[0]==1?16384:32768;break;
            case KeyEvent.KEYCODE_DPAD_RIGHT:case KeyEvent.KEYCODE_D:bit=overlay.values[0]==1?8192:65536;break;
            case KeyEvent.KEYCODE_W:bit=2048;break;
            case KeyEvent.KEYCODE_S:bit=4096;break;
            case KeyEvent.KEYCODE_I:bit=LOOK_UP;break;
            case KeyEvent.KEYCODE_J:bit=TURN_LEFT;break;
            case KeyEvent.KEYCODE_K:bit=LOOK_DOWN;break;
            case KeyEvent.KEYCODE_L:bit=TURN_RIGHT;break;
            case KeyEvent.KEYCODE_R:bit=16;break;
            case KeyEvent.KEYCODE_BUTTON_SELECT:
                if(e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0){
                    getPreferences(0).edit().remove("folder").apply();recreate();
                }
                return true;
            case KeyEvent.KEYCODE_BACK:
                if(e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0) {
                    if(overlay.values[0]==1)controls.pulse(PAUSE);else finish();
                }
                return true;
            default:return super.dispatchKeyEvent(e);
        }
        if(e.getRepeatCount()==0){
            controls.change(bit,e.getAction()==KeyEvent.ACTION_DOWN);
            view.requestRender();
        }
        return true;
    }
    private final class Overlay extends View {
        final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final String[] pickups={"","MAX AMMO","DOUBLE POINTS","INSTA-KILL","NUKE"};
        volatile int[] values=new int[STATE_SIZE];
        Overlay(Typeface f){super(Play.this);values[0]=-1;p.setTypeface(f);p.setShadowLayer(4,1,2,0xff000000);}
        void line(Canvas c,String text,float x,float y,float size,int color){
            p.setTextSize(size);p.setColor(color);c.drawText(text,x,y,p);
        }
        @Override protected void onDraw(Canvas c) {
            int[] v=values;
            float u=Math.min(getWidth()/1100f,getHeight()/720f);
            if(u<=0)return;
            c.scale(u,u);
            float w=getWidth()/u,h=getHeight()/u;
            int white=0xfff6ebd9,gold=0xfff7bc76;
            p.setTextAlign(Paint.Align.CENTER);
            if(v[0]!=1) {
                c.drawColor(0x95000000);
                line(c,v[0]==3?"GAME OVER":v[0]==2?"PAUSED":"SHADOWS OF EVIL",w/2,h/2-70,68,white);
                if(v[0]<0){line(c,"LOADING",w/2,h/2+16,30,gold);return;}
                line(c,v[0]==3?"ROUND "+v[1]+"    /    "+v[7]+" KILLS":
                    "LT  AIM      RT  FIRE      X  RELOAD / BUY      Y  SWITCH",w/2,h/2,27,white);
                line(c,"A  JUMP      B  MELEE      L3  SPRINT      LB  AMMO",w/2,h/2+42,25,white);
                line(c,v[0]==2?"START   RESUME":v[0]==3?"START   PLAY AGAIN":"START   SOLO",w/2,h/2+130,36,gold);
                if(v[0]==0 || v[0]==3){
                    String[] names={"STARTING ALLEY","JUNCTION","CANALS","WATERFRONT","FOOTLIGHT","SUBWAY"};
                    line(c,"D-PAD LEFT / RIGHT    "+names[v[15]]+(v[15]>0?"    PRACTICE":""),w/2,h-60,22,gold);
                }
                line(c,"SELECT   CHANGE FOLDER",w/2,h-22,18,white);
                return;
            }
            if(v[10]<=0)line(c,"+",w/2,h/2+6,20,white);
            if(v[16]>0)line(c,pickups[v[16]],w/2,136,32,gold);
            if(v[17]>0)line(c,"DOUBLE POINTS    "+v[17],w/2,h-67,22,gold);
            if(v[18]>0)line(c,"INSTA-KILL    "+v[18],w/2,h-38,22,gold);
            if(v[10]<0)line(c,"QUICK REVIVE",164,h-128,19,0xff83dcff);
            line(c,""+v[2],173,h-55,36,gold);
            if((v[22]&1)!=0)line(c,"SUMMONING KEY",184,h-153,18,gold);
            if((v[22]&2)!=0)line(c,"FOUNTAIN PEN",184,h-178,18,gold);
            int worms=Integer.bitCount(v[22]&20);
            if(worms>0)line(c,worms==2?"GATEWORM  x2":"GATEWORM",184,h-178-((v[22]&2)!=0?25:0),18,gold);
            if((v[22]&8)!=0)line(c,"DETECTIVE BADGE",184,h-203,18,gold);
            if(v[28]!=-1)line(c,v[29]>0?"RETURN TO THE RITUAL    "+v[29]:
                    v[28]==-2?"RITUAL COMPLETE":v[28]==-3?"RITUAL FAILED":
                    "DEFEND THE RITUAL    "+v[28]+"%",w/2,106,23,gold);
            if(v[19]>0) {
                line(c,"BEAST    "+v[19],w-125,h-76,29,0xffe2b7ff);
                line(c,"X   RETURN",w-125,h-33,20,white);
            } else {
                line(c,""+v[4],w-115,h-42,47,white);
                line(c,""+v[5],w-49,h-46,28,white);
                line(c,v[6]!=0?"RK5":"BLOODHOUND",w-99,h-106,21,gold);
            }
            if(v[3]<100)line(c,""+v[3]+" HP",173,h-28,22,0xffff6a52);
            String message=v[10]>0?"REVIVING   "+v[10]:
                    v[20]==11?"X   PLACE DETECTIVE BADGE":
                    v[20]==10?(v[19]>0?"B   SMASH CRATE":"X   TAKE DETECTIVE BADGE"):
                    v[20]==9?"SUMMONING KEY REQUIRED":v[20]==8?"X   TAKE GATEWORM":v[20]==7?"X   BEGIN RITUAL":
                    v[20]==6?"X   PLACE FOUNTAIN PEN":v[20]==5?"X   TAKE FOUNTAIN PEN":
                    v[20]==4?"RT   SHOCK":v[20]==3?"LT   GRAPPLE":
                    v[20]==2?(v[19]>0?"B   SMASH CRATE":"X   TAKE SUMMONING KEY"):
                    v[20]==1?"X   BECOME THE BEAST   /   "+v[21]:v[19]>0?"":v[8]==-1?"QUICK REVIVE NEEDS POWER":
                    v[8]<0?"X   QUICK REVIVE   "+(-v[8]):
                    v[8]>2?"X   OPEN GATE   "+v[8]:v[8]==1?"X   RK5   500":v[8]==2?"X   RK5 AMMO   250":
                    v[9]!=0?"RELOADING":v[4]==0 && v[5]==0?"LB   AMMO   500":"";
            if(!message.isEmpty())line(c,message,w/2,h/2+96,24,gold);
        }
    }
    // MediaPlayer operations stay on the same worker that opened the bank.
    private static void releaseStreams(MediaPlayer[] players){
        io.execute(()->{for(MediaPlayer p:players)if(p!=null)p.release();});
    }
    private static void playStream(MediaPlayer p,boolean loop){
        io.execute(()->{
            float gain=loop?.32f:.65f;
            p.setVolume(gain,gain);p.setLooping(loop);
            if(p.isPlaying())p.seekTo(0);
            p.start();
        });
    }
    private int ritualStream;
    private void updateRitualLoop(int cue){
        if(ritualCue==cue)return;
        if(ritualCue>=0 && streams[ritualCue]!=null){
            MediaPlayer old=streams[ritualCue];
            io.execute(()->{if(old.isPlaying())old.pause();old.seekTo(0);});
        }
        if(ritualStream!=0){audio.stop(ritualStream);ritualStream=0;}
        ritualCue=cue;
        if(cue<0)return;
        if(streams[cue]!=null)playStream(streams[cue],true);
        else if(sound[cue]!=0)ritualStream=audio.play(sound[cue],.32f,.32f,2,-1,1);
    }
    private void stopTransformer(){
        if(transformerStream!=0)audio.stop(transformerStream);
        transformerStream=0;
    }
    @Override protected void onPause(){
        background=true;controls.reset();
        if(view!=null)view.onPause();
        stopTransformer();
        updateRitualLoop(-1);
        super.onPause();
    }
    @Override protected void onResume(){
        super.onResume();background=false;
        if(view!=null){view.onResume();view.requestRender();}
    }
    @Override protected void onDestroy(){
        if(streams!=null)releaseStreams(streams);
        if(audio!=null)audio.release();
        if(session!=0)destroy(session);
        super.onDestroy();
    }
}
