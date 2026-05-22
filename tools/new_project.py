#!/usr/bin/python
#coding=utf-8
"""
****************************************************************************
 Copyright (c) 2024 cocos2d-x.org

 http://www.cocos2d-x.org

 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
****************************************************************************
"""

import os
import sys
import shutil
import re
import json
import argparse

def replace_in_file(file_path, old_str, new_str):
    if not os.path.exists(file_path):
        return
    with open(file_path, 'r', encoding='utf-8') as f:
        content = f.read()
    content = content.replace(old_str, new_str)
    with open(file_path, 'w', encoding='utf-8') as f:
        f.write(content)

def main():
    parser = argparse.ArgumentParser(description='Create a new cocos2d-x project.')
    parser.add_argument('-n', '--name', required=True, help='Project name')
    parser.add_argument('-k', '--package', required=True, help='Package name (e.g., com.example.mygame)')
    parser.add_argument('-d', '--directory', required=True, help='Output directory')
    parser.add_argument('-l', '--language', default='cpp', help='Programming language (only cpp supported in unified pipeline)')
    
    args = parser.parse_args()
    
    if args.language != 'cpp':
        print("Error: Only 'cpp' language is supported by the unified module pipeline at this time.")
        sys.exit(1)

    cocos_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    template_dir = os.path.join(cocos_root, "templates", "cpp-template-default")
    output_dir = os.path.join(args.directory, args.name)
    
    if os.path.exists(output_dir):
        print("Error: Directory '{}' already exists.".format(output_dir))
        sys.exit(1)
        
    print("Copying template from '{}' to '{}'...".format(template_dir, output_dir))
    shutil.copytree(template_dir, output_dir)
    
    # Copy the shared modules definition file into the new project
    # to make the project self-contained.
    modules_def_src = os.path.join(cocos_root, "templates", "modules-def.json")
    modules_def_dst = os.path.join(output_dir, "modules-def.json")
    if os.path.exists(modules_def_src):
        shutil.copy2(modules_def_src, modules_def_dst)
    else:
        print("Warning: Could not find shared modules definition at '{}'".format(modules_def_src))
    
    # Update base path in modules.json to point to the local copy
    modules_json_path = os.path.join(output_dir, "modules.json")
    with open(modules_json_path, 'r', encoding='utf-8') as f:
        cfg = json.load(f)
    
    if "base" in cfg and cfg["base"] == "../modules-def.json":
        cfg["base"] = "modules-def.json"
        with open(modules_json_path, 'w', encoding='utf-8') as f:
            json.dump(cfg, f, indent=2)
            
    # 1. Update project name and package name
    old_name = "HelloCpp"
    old_pkg = "org.cocos2dx.hellocpp"
    new_name = args.name
    new_pkg = args.package
    
    # Files to replace project name
    files_to_rename_proj = [
        "CMakeLists.txt",
        "Classes/AppDelegate.cpp",
        "proj.win32/main.cpp",
        "proj.android/settings.gradle",
        "proj.android/app/res/values/strings.xml",
        "proj.ios_mac/ios/main.m",
        "proj.ios_mac/ios/Prefix.pch"
    ]
    
    # Files to replace package name
    files_to_rename_pkg = [
        "proj.android/app/build.gradle",
        "proj.android/app/AndroidManifest.xml",
        "proj.ios_mac/mac/Info.plist",
        "proj.ios_mac/ios/Info.plist"
    ]
    
    print("Renaming project from '{}' to '{}'...".format(old_name, new_name))
    for f in files_to_rename_proj:
        replace_in_file(os.path.join(output_dir, f), old_name, new_name)
        
    print("Renaming package from '{}' to '{}'...".format(old_pkg, new_pkg))
    for f in files_to_rename_pkg:
        replace_in_file(os.path.join(output_dir, f), old_pkg, new_pkg)
        
    # 2. Update modules.json project info
    modules_json_path = os.path.join(output_dir, "modules.json")
    with open(modules_json_path, 'r', encoding='utf-8') as f:
        cfg = json.load(f)
        
    cfg["project"]["app_name_cmake"] = new_name
    cfg["project"]["app_name_android"] = new_name
    cfg["project"]["app_name_java_lib"] = new_name
    cfg["project"]["package_name"] = new_pkg
    # Activity class name is usually derived from package
    cfg["project"]["app_activity_class"] = new_pkg + ".AppActivity"
    
    with open(modules_json_path, 'w', encoding='utf-8') as f:
        json.dump(cfg, f, indent=2)
        
    # 3. Update AppActivity.java package declaration (it is generated, but we need to ensure path matches)
    # Since gen_project_modules.py generates it based on modules.json, we don't need to manually create the directory structure
    # But we should remove the pre-existing AppActivity.java if it exists to avoid conflicts
    # Actually, gen_project_modules.py will overwrite it.
    
    # 4. Run gen_project_modules.py to update all generated files
    print("Running module configuration generator...")
    gen_script = os.path.join(cocos_root, "tools", "gen_project_modules.py")
    ret = os.system('python "{}" --project "{}"'.format(gen_script, output_dir))
    if ret != 0:
        print("Warning: Failed to run gen_project_modules.py.")
    else:
        print("Project configuration generated successfully.")
        
    print("\nProject created successfully at: {}".format(output_dir))
    print("You can now open the project in your IDE or build it with CMake/Android Studio.")

if __name__ == "__main__":
    main()
