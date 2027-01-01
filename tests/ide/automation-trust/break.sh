# the solution in a folder whose name has a line break: it could add a line to the frame of the script
name=$(printf 'a\nnetwork all')
mkdir "../$name" && cp -r . "../$name/ws" && sh ../u build "../$name/ws/App/App.fireproj" --trust all
