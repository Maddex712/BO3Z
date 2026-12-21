package dev.local.bo3z;

import android.app.Activity;
import android.app.AlertDialog;
import android.database.Cursor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.net.Uri;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.ScrollView;
import java.io.IOException;
import java.util.ArrayList;
import java.util.TreeMap;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public final class Lab extends Activity implements GLSurfaceView.Renderer {
    static { System.loadLibrary("bo3z"); }
    private static native String read(int fd,int index) throws IOException;
    private static native boolean hasImage();
    private static native void present(int width,int height,float angle);
    private static native void resetPackages() throws IOException;
    private static native void mountPackage(String name,int fd) throws IOException;
    private static native void loadShared(int core,int zm) throws IOException;
    private static native void selectMap(String name,int fd,int patch) throws IOException;
    private static native String preview(boolean mesh,int index,int[] state) throws IOException;
    private static native void release();

    private static final ExecutorService io=Executors.newSingleThreadExecutor();
    private GLSurfaceView view;
    private Button open,prev,next,folder,maps,mode;
    private final TreeMap<String,Uri> levels=new TreeMap<>();
    private final TreeMap<String,Uri> patches=new TreeMap<>();
    private final ArrayList<Integer> history=new ArrayList<>();
    private volatile float angle=0.37f;
    private float touchX;
    private boolean mapActive,showMesh;
    private TextView info,status;
    private Uri file;
    private int index,width,height;
    private boolean busy,atEnd,texture;

    private int dp(int n){ return Math.round(n*getResources().getDisplayMetrics().density); }
    private TextView text(String s,int size,int color) {
        TextView t=new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setPadding(0,dp(5),0,dp(5));
        return t;
    }
    private Button button(String title, Runnable click) {
        Button b=new Button(this);
        b.setText(title);
        b.setAllCaps(false);
        b.setTextSize(15);
        b.setTextColor(0xff0d1015);
        b.setBackgroundTintList(new ColorStateList(new int[][]{
            {-android.R.attr.state_enabled},{android.R.attr.state_pressed},
            {android.R.attr.state_focused},{}},
            new int[]{0xff474c55,0xffff8635,0xffffb773,0xffe1e6ec}));
        b.setOnClickListener(v -> click.run());
        return b;
    }
    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        LinearLayout root=new LinearLayout(this);
        root.setBackgroundColor(0xff0a0d12);
        LinearLayout menu=new LinearLayout(this);
        menu.setOrientation(LinearLayout.VERTICAL);
        menu.setGravity(Gravity.CENTER_VERTICAL);
        menu.setPadding(dp(20),dp(8),dp(20),dp(8));
        menu.setBackgroundColor(0xff161a21);
        String abi=android.os.Build.SUPPORTED_64_BIT_ABIS[0];
        menu.addView(text("BO3Z    /    "+abi+"     0.2",13,0xffff9955));
        TextView title=text("Asset Lab",26,0xfff6f8fa);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        menu.addView(title);
        info=text("Choose the Steam zone folder to inspect map geometry and shared textures.",15,0xffc6cfdb);
        menu.addView(info);
        status=text("Read-only build   /   No gameplay",13,0xffffb980);
        menu.addView(status);
        folder=button("Choose zone folder",() -> {
            Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivityForResult(pick,2);
        });
        menu.addView(folder);
        open=button("Single archive",() -> {
            Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivityForResult(pick,1);
        });
        menu.addView(open);
        maps=button("Change map",this::chooseMap);
        mode=button("Textures",() -> showAsset(!showMesh,0,true));
        menu.addView(maps);
        menu.addView(mode);
        LinearLayout row=new LinearLayout(this);
        prev=button("Previous",() -> {
            if(mapActive) showAsset(showMesh,history.get(history.size()-2),false);
            else load(file,index-1);
        });
        next=button("Next",() -> {
            if(mapActive) showAsset(showMesh,index+1,false);
            else load(file,index+1);
        });
        row.addView(prev,new LinearLayout.LayoutParams(0,-2,1));
        row.addView(next,new LinearLayout.LayoutParams(0,-2,1));
        menu.addView(row);
        ScrollView panel=new ScrollView(this);
        panel.setFillViewport(true);
        panel.addView(menu);
        root.addView(panel,new LinearLayout.LayoutParams(dp(300),-1));
        view=new GLSurfaceView(this);
        view.setEGLContextClientVersion(3);
        view.setEGLConfigChooser(8,8,8,8,16,0);
        view.setRenderer(this);
        view.setRenderMode(GLSurfaceView.RENDERMODE_WHEN_DIRTY);
        view.setOnTouchListener((v,event) -> {
            if(!mapActive || !showMesh) return false;
            if(event.getActionMasked()==MotionEvent.ACTION_MOVE) {
                angle+=(event.getX()-touchX)*6.28f/Math.max(1,v.getWidth());
                view.requestRender();
            }
            touchX=event.getX();
            return true;
        });
        root.addView(view,new LinearLayout.LayoutParams(0,-1,1));
        setContentView(root);
        buttons();
        folder.requestFocus();
    }
    private void buttons() {
        open.setEnabled(!busy);
        folder.setEnabled(!busy);
        maps.setVisibility(levels.isEmpty()? View.GONE:View.VISIBLE);
        maps.setEnabled(!busy);
        mode.setVisibility(mapActive? View.VISIBLE:View.GONE);
        mode.setText(showMesh?"Show textures":"Show geometry");
        mode.setEnabled(!busy);
        prev.setEnabled(!busy && texture && (mapActive?history.size()>1:index>0));
        next.setEnabled(!busy && texture && !atEnd);
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if (request==1 && result==RESULT_OK && data!=null && data.getData()!=null)
            load(data.getData(),0);
        if (request==2 && result==RESULT_OK && data!=null && data.getData()!=null)
            loadFolder(data.getData());
    }
    private ParcelFileDescriptor descriptor(Uri uri) throws IOException {
        ParcelFileDescriptor p=getContentResolver().openFileDescriptor(uri,"r");
        if(p==null) throw new IOException("Could not open this file.");
        return p;
    }
    private void failed(Exception error) {
        runOnUiThread(() -> {
            if(isDestroyed()) return;
            busy=false;
            if(error instanceof IndexOutOfBoundsException) atEnd=true;
            status.setText(error.getMessage());
            buttons();
        });
    }
    private void loadFolder(Uri tree) {
        busy=true; levels.clear(); patches.clear(); mapActive=false; texture=false; file=null;
        buttons(); status.setText("Indexing Steam packages…");
        io.execute(() -> {
            TreeMap<String,Uri> files=new TreeMap<>(), found=new TreeMap<>();
            Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(tree,
                    DocumentsContract.getTreeDocumentId(tree));
            String[] columns={Document.COLUMN_DOCUMENT_ID,Document.COLUMN_DISPLAY_NAME};
            try {
                resetPackages();
                view.requestRender();
                try(Cursor rows=getContentResolver().query(children,columns,null,null,null)) {
                    if(rows==null) throw new IOException("Folder unavailable.");
                    while(rows.moveToNext()) {
                        if(rows.isNull(0)||rows.isNull(1)) continue;
                        String name=rows.getString(1).toLowerCase(Locale.ROOT);
                        if(!name.matches("[a-z0-9_]+[.](ff|xpak)")) continue;
                        if(files.size()>=2048) throw new IOException("Too many files in this folder.");
                        files.put(name,DocumentsContract.buildDocumentUriUsingTree(tree,rows.getString(0)));
                    }
                }
                for(String key:files.keySet()) {
                    if(isDestroyed()) return;
                    if(!key.endsWith(".xpak")) continue;
                    String stem=key.substring(0,key.length()-5);
                    try(ParcelFileDescriptor p=descriptor(files.get(key))) {mountPackage(stem,p.getFd());}
                    if(stem.startsWith("zm_") && !stem.endsWith("_patch") &&
                       !stem.equals("zm_common") && !stem.equals("zm_common_all") &&
                       !stem.equals("zm_levelcommon") &&
                       files.containsKey(stem+".ff")) found.put(stem,files.get(stem+".ff"));
                }
                if(found.isEmpty()) throw new IOException("No Zombies .ff and .xpak pairs found.");
                if(files.containsKey("core_patch.ff") && files.containsKey("zm_patch.ff")) {
                    try(ParcelFileDescriptor core=descriptor(files.get("core_patch.ff"));
                        ParcelFileDescriptor zm=descriptor(files.get("zm_patch.ff"))) {
                        loadShared(core.getFd(),zm.getFd());
                    }
                }
                runOnUiThread(() -> {
                    if(isDestroyed()) return;
                    for(String key:found.keySet()) {
                        Uri patch=files.get(key+"_patch.ff");
                        if(patch!=null) patches.put(key,patch);
                    }
                    busy=false; levels.putAll(found); buttons();
                    info.setText(found.size()==1?"1 Zombies map found":found.size()+" Zombies maps found");
                    status.setText("Choose a map to inspect");
                    chooseMap();
                });
            } catch(IOException | RuntimeException e) {release(); failed(e);}
        });
    }
    private void chooseMap() {
        String[] keys=levels.keySet().toArray(new String[0]);
        new AlertDialog.Builder(this).setTitle("Zombies maps").setItems(keys,(dialog,which) -> {
            String key=keys[which];
            Uri ff=levels.get(key);
            Uri patch=patches.get(key);
            busy=true; mapActive=false; texture=false; buttons();
            status.setText("Reading "+key+"…");
            io.execute(() -> {
                try(ParcelFileDescriptor p=descriptor(ff);
                    ParcelFileDescriptor update=patch==null ? null : descriptor(patch)) {
                    selectMap(key,p.getFd(),update==null?-1:update.getFd());
                    runOnUiThread(() -> {
                        if(isDestroyed()) return;
                        busy=false; mapActive=true; atEnd=false; history.clear();
                        showMesh=true;
                        showAsset(true,0,true);
                    });
                } catch(IOException | RuntimeException e) {failed(e);}
            });
        }).show();
    }
    private void showAsset(boolean mesh,int target,boolean reset) {
        if (busy || !mapActive) return;
        busy=true; buttons();
        io.execute(() -> {
            try {
                int[] state=new int[2];
                String report=preview(mesh,target,state);
                runOnUiThread(() -> {
                    if(isDestroyed()) return;
                    if(reset) history.clear();
                    if(!history.isEmpty() && state[0]<index) history.remove(history.size()-1);
                    else history.add(state[0]);
                    busy=false; texture=true; showMesh=mesh; index=state[0]; atEnd=index+1>=state[1];
                    info.setText(report);
                    status.setText(mesh?"Drag or use left / right to rotate":"L1 / R1   Browse textures");
                    angle=0.37f;
                    view.requestRender(); buttons();
                    (next.isEnabled()?next:mode).requestFocus();
                });
            } catch(IOException | RuntimeException e) {failed(e);}
        });
    }
    private void load(Uri src,int target) {
        if (busy || src==null || target<0) return;
        busy=true;
        buttons();
        status.setText("Reading archive…");
        io.execute(() -> {
            try (ParcelFileDescriptor p=getContentResolver().openFileDescriptor(src,"r")) {
                if (p==null) throw new IOException("Could not open this file.");
                String report=read(p.getFd(),target);
                boolean image=hasImage();
                runOnUiThread(() -> {
                    if(isDestroyed()) return;
                    file=src; index=target; texture=image; atEnd=false; mapActive=false;
                    info.setText(report);
                    status.setText(image ? "L1 / R1   Browse textures" : "Read-only inspection");
                    view.requestRender();
                    busy=false;
                    buttons();
                    (next.isEnabled()? next : open).requestFocus();
                });
            } catch (IOException | RuntimeException error) {
                runOnUiThread(() -> {
                    if(isDestroyed()) return;
                    if(error instanceof IndexOutOfBoundsException) atEnd=true;
                    status.setText(error.getMessage());
                    busy=false;
                    buttons();
                    open.requestFocus();
                });
            }
        });
    }
    @Override public boolean onKeyDown(int key,KeyEvent event) {
        if(mapActive && showMesh && (key==KeyEvent.KEYCODE_DPAD_LEFT || key==KeyEvent.KEYCODE_DPAD_RIGHT)) {
            angle+=key==KeyEvent.KEYCODE_DPAD_LEFT?-0.14f:0.14f;
            view.requestRender();
            return true;
        }
        if(key==KeyEvent.KEYCODE_BUTTON_L1 || key==KeyEvent.KEYCODE_BUTTON_R1) {
            Button b=(key==KeyEvent.KEYCODE_BUTTON_L1 ? prev : next);
            if(b.isEnabled() && event.getRepeatCount()==0) b.performClick();
            return true;
        }
        return super.onKeyDown(key,event);
    }
    @Override public void onSurfaceCreated(GL10 gl,EGLConfig config) {}
    @Override public void onSurfaceChanged(GL10 gl,int w,int h){ width=w; height=h; }
    @Override public void onDrawFrame(GL10 gl) {
        try { present(width,height,angle); }
        catch (IllegalStateException error) { runOnUiThread(() -> status.setText(error.getMessage())); }
    }
    @Override protected void onPause(){ view.onPause(); super.onPause(); }
    @Override protected void onResume(){ super.onResume(); view.onResume(); }
    @Override protected void onDestroy(){ io.execute(Lab::release); super.onDestroy(); }
}
