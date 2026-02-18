// C++ includes
#include <math.h>
#include <stdio.h>
// PS3 SDK includes
#include <PSGL/psgl.h>
#include <sys/spu_initialize.h>
#include <sys/process.h>
#include <sysutil/sysutil_common.h>

// Set process parameters (priority 1001 and stack size 64KB)
SYS_PROCESS_PARAM(1001, 0x10000)

// Global variable to control the main loop
bool g_running = true;

// Callback function for system events (like exit requests)
void sysutil_callback(uint64_t status, uint64_t param, void* userdata) {
	(void)param; (void)userdata;
	if (status == CELL_SYSUTIL_REQUEST_EXITGAME) {
		g_running = false;
	}
}

// Function to initialize graphics settings
void initGraphics(GLuint width, GLuint height)
{
	glViewport(0, 0, width, height); // sets vieport to fullscreen

	glMatrixMode(GL_PROJECTION); // switch to projection matrix
	glLoadIdentity(); // reset projection matrix

	glOrthof(0.0f, (float)width, (float)height, 0.0f, -1.0f, 1.0f); // set orthographic projection with origin at top-left

	glMatrixMode(GL_MODELVIEW);  // switch to modelview matrix
	glLoadIdentity(); // reset modelview matrix

	glClearColor(1.0f, 0.75f, 0.8f, 1.0f); // set clear color to a light pink (RGBA)
}

// Function to load a TGA image file and return pixel data
unsigned char* loadTGA(const char* filename, int* width, int* height) {
	FILE* f = fopen(filename, "rb");
	if (!f) return NULL;

	unsigned char header[18];
	fread(header, 1, 18, f);

	*width = header[12] + (header[13] << 8); // TGA width is stored in bytes 12 and 13
	*height = header[14] + (header[15] << 8); // TGA height is stored in bytes 14 and 15

	// We assume 32-bit (4 bytes: RGBA)
	int size = (*width) * (*height) * 4;
	unsigned char* data = (unsigned char*)malloc(size);
	if (!data) { fclose(f); return NULL; }

	fread(data, 1, size, f);
	fclose(f);

	// TGA files store color in BGRA order, we need to convert it to RGBA
	for (int i = 0; i < size; i += 4) {
		unsigned char temp = data[i]; // Store Blue in temp
		data[i] = data[i + 2]; // Red goes to Blue
		data[i + 2] = temp; // Blue goes to Red
	}

	return data;
}

int main()
{
	sys_spu_initialize(6, 1); // Initialize SPU with 6 SPUs and 1 thread per SPU

	cellSysutilRegisterCallback(0, sysutil_callback, NULL); // Register the system callback for handling events (like exit requests)

	// Initialize PSGL with specific options
	PSGLinitOptions initOpts;
	initOpts.enable = PSGL_INIT_MAX_SPUS | PSGL_INIT_INITIALIZE_SPUS;
	initOpts.maxSPUs = 1;
	initOpts.initializeSPUs = false;
	initOpts.persistentMemorySize = 0;
	initOpts.transientMemorySize = 0;
	initOpts.errorConsole = 0;
	initOpts.fifoSize = 0;
	initOpts.hostMemorySize = 128 * 1024 * 1024; // 128MB

	psglInit(&initOpts); // Initialize PSGL with the specified options

	// Set up device parameters based on the current video output resolution
	PSGLdeviceParameters params;
	params.enable = PSGL_DEVICE_PARAMETERS_COLOR_FORMAT | PSGL_DEVICE_PARAMETERS_DEPTH_FORMAT | PSGL_DEVICE_PARAMETERS_WIDTH_HEIGHT;
	params.colorFormat = GL_ARGB_SCE;
	params.depthFormat = GL_DEPTH_COMPONENT24;

	// Get the current video output state to determine the resolution
	CellVideoOutState videoState;
	cellVideoOutGetState(CELL_VIDEO_OUT_PRIMARY, 0, &videoState);

	// Set device parameters based on the detected resolution
	if (videoState.displayMode.resolutionId == CELL_VIDEO_OUT_RESOLUTION_1080) {
		printf("Full HD 1080p\n");
		params.width = 1920;
		params.height = 1080;
	}
	else if (videoState.displayMode.resolutionId == CELL_VIDEO_OUT_RESOLUTION_480) {
		printf("NTSC 480p\n");
		params.width = 720;
		params.height = 480;
	}
	else if (videoState.displayMode.resolutionId == CELL_VIDEO_OUT_RESOLUTION_576) {
		printf("PAL 576p\n");
		params.width = 720;
		params.height = 576;
	}
	else {
		printf("HD 720p\n");
		params.width = 1280;
		params.height = 720;
	}

	// Create the PSGL device and context, and make it current
	PSGLdevice *device = psglCreateDeviceExtended(&params);
	PSGLcontext *context = psglCreateContext();
	psglMakeCurrent(context, device);;
	psglResetCurrentContext();

	// Get the dimensions of the render buffer
	GLuint w, h;
	psglGetRenderBufferDimensions(device, &w, &h);

	// Initialize graphics settings (like viewport and projection)
	initGraphics(w, h);

	// Enable VSync 60 FPS
	glEnable(GL_VSYNC_SCE);

	// Create a texture
	GLuint textureID;
	glGenTextures(1, &textureID);
	glBindTexture(GL_TEXTURE_2D, textureID);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	// Load the TGA image and get pixel data
	int imgW, imgH;
	unsigned char* pixelData = loadTGA("/dev_hdd0/game/VIBE00001/USRDIR/smile.tga", &imgW, &imgH);
	if (pixelData) {
		printf("Vibebrew Success: Loaded %dx%d texture!\n", imgW, imgH);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, imgW, imgH, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixelData);
		free(pixelData);
	}
	else {
		printf("Vibebrew Error: Could not find myImage.tga\n");
	}

	// Set up initial position, speed, and tint color for the moving box
	float boxSize = 200.0f;
	float posX = ((float)w / 2.0f) - (boxSize / 2.0f); // find center horizontally
	float posY = ((float)h / 2.0f) - (boxSize / 2.0f); // find center vertically
	float speedX = 5.0f; // horizontal speed
	float speedY = 4.0f; // vertical speed (different from horizontal for more interesting movement)
	// Initial tint color (white)
	float tintR = 1.0f;
	float tintG = 1.0f;
	float tintB = 1.0f;

	// Enable blending for transparency
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// Main loop
	while (g_running)
	{
		cellSysutilCheckCallback(); // Check for system events (like exit requests)

		// Clear the screen for the new frame
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		// Update the position of the box
		posX += speedX;
		posY += speedY;

		// Check for vertical collision and reverse direction if needed, also change tint color randomly
		if (posX + boxSize > (float)w || posX < 0) {
			speedX *= -1.0f;
			tintR = (float)(rand() % 255) / 255.0f;
			tintG = (float)(rand() % 255) / 255.0f;
			tintB = (float)(rand() % 255) / 255.0f;
		}

		// Check for horizontal collision and reverse direction if needed, also change tint color randomly
		if (posY + boxSize >(float)h || posY < 0) {
			speedY *= -1.0f;
			tintR = (float)(rand() % 255) / 255.0f;
			tintG = (float)(rand() % 255) / 255.0f;
			tintB = (float)(rand() % 255) / 255.0f;
		}

		// Define the vertices of the square (two triangles forming a rectangle)
		float squareVertices[] = {
			posX, posY, 0.0f,
			posX + boxSize, posY, 0.0f,
			posX, posY + boxSize, 0.0f,
			posX + boxSize, posY + boxSize, 0.0f
		};

		// Define the texture coordinates corresponding to the vertices (flipped vertically for TGA texture)
		float texCoords[] = {
			0.0f, 1.0f, // Top Left
			1.0f, 1.0f, // Top Right
			0.0f, 0.0f, // Bottom Left
			1.0f, 0.0f  // Bottom Right
		};

		// Bind texture
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

		// Enable vertex and texture coordinate arrays
		glEnableClientState(GL_VERTEX_ARRAY);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);

		// Set pointers to vertex and texture coordinate data
		glVertexPointer(3, GL_FLOAT, 0, squareVertices);
		glTexCoordPointer(2, GL_FLOAT, 0, texCoords);

		// Set the tint color and draw the textured square
		glColor4f(tintR, tintG, tintB, 1.0f);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

		// Disable client states and texture after drawing
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		glDisableClientState(GL_VERTEX_ARRAY);
		glDisable(GL_TEXTURE_2D);

		psglSwap(); // Swap buffers to display the current frame
		glFinish(); // Required for VSync to work properly, ensures all OpenGL commands are finished before the next frame
	}

	// Clean up resources and exit PSGL
	psglDestroyContext(context);
	psglDestroyDevice(device);
	psglExit();

	// Unregister the system callback before exiting
	cellSysutilUnregisterCallback(0);

	// Return success
	return 0;
}
