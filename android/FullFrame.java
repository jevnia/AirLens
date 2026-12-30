package com.local.airlens;

import android.graphics.SurfaceTexture;
import android.opengl.*;
import android.os.Handler;
import android.util.Size;
import android.view.Surface;
import java.nio.*;
import java.util.function.Consumer;
import static android.opengl.EGL14.*;
import static android.opengl.GLES20.*;
import static android.opengl.GLES11Ext.GL_TEXTURE_EXTERNAL_OES;

// Keep the negotiated stream size across orientation changes. Fit a real 4:3 camera surface into
// the encoder, without a CPU readback. All GL operations run on the camera handler.
final class FullFrame {
    private EGLDisplay display=EGL_NO_DISPLAY;
    private EGLContext context=EGL_NO_CONTEXT;
    private EGLSurface window=EGL_NO_SURFACE;
    private Surface sink;
    private SurfaceTexture source;
    private final float[] transform=new float[16];
    private final FloatBuffer quad=ByteBuffer.allocateDirect(8*4)
        .order(ByteOrder.nativeOrder()).asFloatBuffer();
    private int matrix;

    // Run on the camera handler, like the GL callbacks. Never renegotiate
    // the MediaCodec surface when the device is moved.
    private int angle;
    void setAngle(int degrees){angle=degrees;}
    static boolean portrait(int degrees){return degrees==90||degrees==270;}
    static int activeWidth(int width,int height,int degrees){
        return Math.min(width,portrait(degrees)?height*3/4:height*4/3);
    }
    static int activeHeight(int width,int height,int degrees){
        return Math.min(height,portrait(degrees)?width*4/3:width*3/4);
    }
    static int follow(int sensor,boolean front,int device){
        return (sensor+(front?-device:device)+360)%360;
    }
    // Switch only after moving 10 degrees beyond the nearest quadrant.
    static int quadrant(int previous,int raw){
        if(raw<0)return previous;
        int distance=Math.abs(previous-raw);
        if(previous>=0&&Math.min(distance,360-distance)<55)return previous;
        return ((raw+45)/90*90)%360;
    }

    static Size cameraSize(Size[] sizes,int height){
        Size best=null;
        for(Size s:sizes){
            int h=s.getHeight();
            if(3*s.getWidth()!=4*h)continue;
            if(best==null || (best.getHeight()<height ? h>best.getHeight()
                : h>=height&&h<best.getHeight()))best=s;
        }
        if(best==null)throw new IllegalStateException("镜头不支持 4∶3");
        return best;
    }
    // SurfaceTexture includes the camera's display orientation and possibly a
    // selfie mirror. The encoder must instead match the native 4:3 buffer axes.
    // Retain the sampled rectangle (including sampling insets) and GL's Y flip.
    static void sensorAxes(float[] m){
        float x=m[0], y=m[1], u=m[4], v=m[5];
        float width=Math.abs(x)+Math.abs(u), height=Math.abs(y)+Math.abs(v);
        m[12]+=(x+u-width)*.5f;
        m[13]+=(y+v+height)*.5f;
        m[0]=width; m[4]=0;
        m[1]=0; m[5]=-height;
    }
    // Inverse mapping from the output quad to the unrotated source.
    // GL has its origin at the bottom left. Positive degrees rotate clockwise.
    static void rotate(float[] m,int degrees){
        if(degrees==0)return;
        float w=m[0], h=-m[5];
        if(degrees==180){
            m[0]=-w; m[5]=h; m[12]+=w; m[13]-=h;
        }else{
            m[0]=m[5]=0;
            if(degrees==90){m[4]=-w; m[1]=-h; m[12]+=w;}
            else{m[4]=w; m[1]=h; m[13]-=h;}
        }
    }
    private static void check(boolean ok){
        if(!ok)throw new IllegalStateException("EGL "+Integer.toHexString(eglGetError()));
    }
    private static int shader(int type,String code){
        int id=glCreateShader(type);
        glShaderSource(id,code);
        glCompileShader(id);
        int[] result=new int[1];
        glGetShaderiv(id,GL_COMPILE_STATUS,result,0);
        if(result[0]==0)throw new IllegalStateException(glGetShaderInfoLog(id));
        return id;
    }
    Surface open(Surface encoder,Size size,int width,int height,Handler handler,Consumer<Exception> error){
        sink=encoder;
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        check(eglInitialize(display,null,0,null,0));
        int[] attrs={EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,0x3142,1,EGL_NONE}; // EGL_RECORDABLE_ANDROID
        EGLConfig[] configs=new EGLConfig[1];
        int[] count=new int[1];
        check(eglChooseConfig(display,attrs,0,configs,0,1,count,0)&&count[0]>0);
        context=eglCreateContext(display,configs[0],EGL_NO_CONTEXT,new int[]{EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE},0);
        check(context!=EGL_NO_CONTEXT);
        window=eglCreateWindowSurface(display,configs[0],encoder,new int[]{EGL_NONE},0);
        check(window!=EGL_NO_SURFACE&&eglMakeCurrent(display,window,window,context));
        int program=glCreateProgram();
        glAttachShader(program,shader(GL_VERTEX_SHADER,
            "attribute vec2 p; uniform mat4 tex; varying vec2 uv;"+
            "void main(){gl_Position=vec4(p,0.,1.);uv=(tex*vec4(p*.5+.5,0.,1.)).xy;}"));
        glAttachShader(program,shader(GL_FRAGMENT_SHADER,
            "#extension GL_OES_EGL_image_external : require\nprecision mediump float;"+
            "uniform samplerExternalOES frame; varying vec2 uv;void main(){gl_FragColor=texture2D(frame,uv);}"));
        glLinkProgram(program);
        glGetProgramiv(program,GL_LINK_STATUS,count,0);
        if(count[0]==0)throw new IllegalStateException(glGetProgramInfoLog(program));
        glUseProgram(program);
        int pos=glGetAttribLocation(program,"p");
        matrix=glGetUniformLocation(program,"tex");
        quad.put(new float[]{-1,-1,1,-1,-1,1,1,1}).position(0);
        glVertexAttribPointer(pos,2,GL_FLOAT,false,0,quad);
        glEnableVertexAttribArray(pos);
        int[] names=new int[1];
        glGenTextures(1,names,0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES,names[0]);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glClearColor(0,0,0,1);

        source=new SurfaceTexture(names[0]);
        source.setDefaultBufferSize(size.getWidth(),size.getHeight());
        source.setOnFrameAvailableListener(frame->{
            if(frame!=source)return;
            try{
                frame.updateTexImage();
                frame.getTransformMatrix(transform);
                sensorAxes(transform);
                rotate(transform,angle);
                int w=activeWidth(width,height,angle),h=activeHeight(width,height,angle);
                glViewport((width-w)/2,(height-h)/2,w,h);
                glUniformMatrix4fv(matrix,1,false,transform,0);
                glClear(GL_COLOR_BUFFER_BIT);
                glDrawArrays(GL_TRIANGLE_STRIP,0,4);
                check(EGLExt.eglPresentationTimeANDROID(display,window,frame.getTimestamp()));
                check(eglSwapBuffers(display,window));
            }catch(RuntimeException e){error.accept(e);}
        },handler);
        return new Surface(source);
    }
    void close(){
        if(source!=null){
            source.setOnFrameAvailableListener(null);
            source.release();
            source=null;
        }
        if(display!=EGL_NO_DISPLAY){
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            if(window!=EGL_NO_SURFACE)eglDestroySurface(display,window);
            if(context!=EGL_NO_CONTEXT)eglDestroyContext(display,context);
            eglReleaseThread();
            eglTerminate(display);
        }
        if(sink!=null)sink.release();
    }
}
