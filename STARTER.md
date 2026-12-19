# Start EdgeFlow on your new laptop

This guide assumes you are moving the project with `EdgeFlow-source.zip` and want to publish it to your own GitHub repository.

Related development chat: https://chatgpt.com/share/6b19c19e-5e4c-83ea-b4ce-ed27555f4b94

## 1. Unzip the project

Extract `EdgeFlow-source.zip` into a normal folder, for example `EdgeFlow`. Move the ZIP itself somewhere outside that folder so it does not get added to Git.

The ZIP contains the EdgeFlow source, tests, scripts, docs, and model fixtures. It does **not** contain generated build folders, the Python virtual environment, Git history, or the ExecuTorch checkout.

## 2. Install the tools

Install Git, CMake, and a C++17 compiler on the new laptop. To build the native inference runner, also install Python and follow the ExecuTorch setup instructions for your platform.

## 3. Create an empty GitHub repository

On GitHub, create a new empty repository. Do not initialize it with a README or license, since this folder already has project files.

## 4. Initialize Git and connect GitHub

Open Terminal (or a shell) in the unzipped project folder and run the following, replacing the URL with the URL of your new GitHub repository:

```bash
git init
git add .
git commit -m "Initial EdgeFlow project"
git branch -M main
git remote add origin https://github.com/YOUR-USERNAME/YOUR-REPOSITORY.git
git push -u origin main
```

GitHub will ask you to authenticate when you push. You can also use GitHub Desktop instead of the Git commands.

Before committing, review the files Git plans to add with `git status`. Do not add passwords, access tokens, build output, or a local Python environment.

## 5. Set up ExecuTorch

The project records ExecuTorch as a Git submodule in `.gitmodules`, at `https://github.com/pytorch/executorch.git`, branch `release/1.5`. Because this ZIP is not a Git clone, the submodule is not downloaded automatically.

To add it as a proper submodule in your new Git repository, run this from the project folder:

```bash
git submodule add -b release/1.5 https://github.com/pytorch/executorch.git third_party/executorch
git add .gitmodules third_party/executorch
git commit -m "Add ExecuTorch submodule"
git push
```

Then follow the ExecuTorch build/setup instructions for the new laptop. When you later clone this GitHub repository on another computer, use:

```bash
git clone --recurse-submodules https://github.com/YOUR-USERNAME/YOUR-REPOSITORY.git
```

The EdgeFlow core can be built independently of ExecuTorch where the CMake configuration permits it. The W1 native inference runner requires the ExecuTorch checkout and its built libraries.

## 6. Build and test

After the required dependencies are installed, start with:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

See `README.md` for the project-specific prerequisites, model fixture notes, parity checks, benchmarks, and sanitizer instructions.
